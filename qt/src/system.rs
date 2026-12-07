use std::{
    ffi::CString,
    sync::{
        Mutex, OnceLock,
        atomic::{AtomicBool, Ordering},
    },
    time::Duration,
};

use ashell_services::{
    airplane::{Airplane, AirplaneCommand, AirplaneData},
    idle_inhibitor::IdleInhibitor,
    upower::{BatteryStatus, PowerProfile, UPower, UPowerCommand, UPowerData},
};
use futures::StreamExt;
use serde::Serialize;
use tokio::sync::mpsc as async_mpsc;

use crate::EventFn;

static AIRPLANE: Mutex<Option<Airplane>> = Mutex::new(None);
static UPDATER: Mutex<Option<UPower>> = Mutex::new(None);
static IDLE: OnceLock<async_mpsc::Sender<bool>> = OnceLock::new();
static AIRPLANE_ON: AtomicBool = AtomicBool::new(false);
static IDLE_ON: AtomicBool = AtomicBool::new(false);

#[derive(Serialize)]
struct AirplaneMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    on: bool,
    can_change: bool,
}

#[derive(Serialize)]
struct IdleMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    on: bool,
    available: bool,
}

#[derive(Serialize)]
struct PowerMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    profile: &'static str,
    #[serde(skip_serializing_if = "Option::is_none")]
    battery: Option<u8>,
    charging: bool,
    status: &'static str,
    #[serde(skip_serializing_if = "Option::is_none")]
    health: Option<u8>,
    #[serde(skip_serializing_if = "Option::is_none")]
    time: Option<u32>,
    #[serde(skip_serializing_if = "Option::is_none")]
    charge_limit: Option<bool>,
    peripherals: Vec<PeripheralItem>,
}

#[derive(Serialize)]
struct PeripheralItem {
    name: String,
    kind: String,
    percentage: u8,
}

pub async fn run_airplane(cb: EventFn) {
    loop {
        match Airplane::connect().await {
            Ok(airplane) => {
                *AIRPLANE.lock().unwrap() = Some(airplane.clone());
                let mut updates = Box::pin(airplane.updates());
                while let Some(data) = updates.next().await {
                    emit_airplane(cb, data);
                }
            }
            Err(err) => log::warn!("airplane connection: {err:#}"),
        }
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
}

pub async fn run_idle(cb: EventFn) {
    let mut inhibitor = match IdleInhibitor::connect() {
        Ok(inhibitor) => inhibitor,
        Err(err) => {
            log::warn!("idle inhibitor: {err:#}");
            emit_idle(cb, false, false);
            return;
        }
    };

    let (sender, mut commands) = async_mpsc::channel(8);
    if IDLE.set(sender).is_err() {
        return;
    }

    emit_idle(cb, inhibitor.is_inhibited(), true);

    while let Some(on) = commands.recv().await {
        if let Err(err) = inhibitor.set(on) {
            log::warn!("idle inhibitor: {err:#}");
        }
        let inhibited = inhibitor.is_inhibited();
        log::info!("idle inhibitor {}", if inhibited { "on" } else { "off" });
        emit_idle(cb, inhibited, true);
    }
}

pub async fn run_power(cb: EventFn) {
    loop {
        match UPower::connect().await {
            Ok(upower) => {
                *UPDATER.lock().unwrap() = Some(upower.clone());
                let mut updates = Box::pin(upower.updates());
                while let Some(data) = updates.next().await {
                    emit_power(cb, data);
                }
            }
            Err(err) => log::warn!("upower connection: {err:#}"),
        }
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
}

pub fn set_airplane(on: bool) {
    let airplane = AIRPLANE.lock().unwrap().clone();
    if let Some(airplane) = airplane {
        crate::runtime().spawn(async move {
            if let Err(err) = airplane.execute(AirplaneCommand::Set(on)).await {
                log::warn!("airplane: {err:#}");
            }
        });
    }
}

pub fn set_idle(on: bool) {
    if let Some(sender) = IDLE.get()
        && let Err(err) = sender.try_send(on)
    {
        log::warn!("idle inhibitor: {err}");
    }
}

pub fn toggle_airplane() {
    set_airplane(!AIRPLANE_ON.load(Ordering::Relaxed));
}

pub fn toggle_idle() {
    set_idle(!IDLE_ON.load(Ordering::Relaxed));
}

pub fn set_power_profile_name(name: &str) -> bool {
    let code = match name {
        "power-saver" => 0,
        "balanced" => 1,
        "performance" => 2,
        _ => return false,
    };
    set_power_profile(code);
    true
}

pub fn set_power_profile(profile: u8) {
    let profile = match profile {
        0 => PowerProfile::PowerSaver,
        2 => PowerProfile::Performance,
        _ => PowerProfile::Balanced,
    };

    let upower = UPDATER.lock().unwrap().clone();
    if let Some(upower) = upower {
        crate::runtime().spawn(async move {
            if let Err(err) = upower
                .execute(UPowerCommand::SetPowerProfile(profile))
                .await
            {
                log::warn!("power profile: {err:#}");
            }
        });
    }
}

fn emit_airplane(cb: EventFn, data: AirplaneData) {
    AIRPLANE_ON.store(data.is_on(), Ordering::Relaxed);
    emit(
        cb,
        &AirplaneMessage {
            kind: "airplane",
            on: data.is_on(),
            can_change: data.can_change(),
        },
    );
}

fn emit_idle(cb: EventFn, on: bool, available: bool) {
    IDLE_ON.store(on, Ordering::Relaxed);
    emit(
        cb,
        &IdleMessage {
            kind: "idle",
            on,
            available,
        },
    );
}

fn emit_power(cb: EventFn, data: UPowerData) {
    let battery = data.system_battery;
    let percentage = battery.map(|battery| battery.capacity.clamp(0, 100) as u8);
    let (status, time) = match battery.map(|battery| battery.status) {
        Some(BatteryStatus::Charging(duration)) => ("charging", Some(duration.as_secs() as u32)),
        Some(BatteryStatus::Discharging(duration)) => {
            ("discharging", Some(duration.as_secs() as u32))
        }
        Some(BatteryStatus::Full) => ("full", None),
        Some(BatteryStatus::NotCharging) => ("not-charging", None),
        Some(BatteryStatus::Unknown) | None => ("unknown", None),
    };
    let health = battery
        .and_then(|battery| battery.health)
        .map(|health| health.percentage().round() as u8);
    let charging = matches!(
        battery.map(|battery| battery.status),
        Some(BatteryStatus::Charging(_))
    );
    let charge_limit = data.charge_limit.map(|limit| limit.enabled);
    let peripherals = data
        .peripherals
        .iter()
        .map(|peripheral| PeripheralItem {
            name: peripheral.name.clone(),
            kind: peripheral.kind.to_string(),
            percentage: peripheral.data.capacity.clamp(0, 100) as u8,
        })
        .collect();

    emit(
        cb,
        &PowerMessage {
            kind: "power",
            profile: match data.power_profile {
                PowerProfile::PowerSaver => "power-saver",
                PowerProfile::Balanced => "balanced",
                PowerProfile::Performance => "performance",
                PowerProfile::Unknown => "unknown",
            },
            battery: percentage,
            charging,
            status,
            health,
            time,
            charge_limit,
            peripherals,
        },
    );
}

pub fn toggle_charge_limit() {
    let upower = UPDATER.lock().unwrap().clone();
    if let Some(upower) = upower {
        crate::runtime().spawn(async move {
            if let Err(err) = upower.execute(UPowerCommand::ToggleChargeLimit).await {
                log::warn!("charge limit: {err:#}");
            }
        });
    }
}

fn emit(cb: EventFn, message: &impl Serialize) {
    let Ok(json) = serde_json::to_string(message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}
