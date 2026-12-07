use std::{
    fs,
    process::Command,
    sync::{Mutex, OnceLock},
    time::Duration,
};

use ashell_services::brightness::{Brightness, BrightnessCommand};
use futures::StreamExt;
use serde::Serialize;
use tokio::sync::mpsc;

use crate::EventFn;

#[derive(Serialize)]
struct Message {
    #[serde(rename = "type")]
    kind: &'static str,
    value: u32,
    max: u32,
    ddc: bool,
}

static BACKLIGHT: Mutex<Option<Brightness>> = Mutex::new(None);
static BACKLIGHT_MAX: Mutex<u32> = Mutex::new(0);
static DDC_BUS: OnceLock<String> = OnceLock::new();
static DDC_MAX: OnceLock<u32> = OnceLock::new();
static DDC_TX: OnceLock<mpsc::Sender<DdcRequest>> = OnceLock::new();
static CALLBACK: OnceLock<EventFn> = OnceLock::new();

const DDC_BATCH: Duration = Duration::from_millis(250);
const DDC_INTERVAL: Duration = Duration::from_secs(1);

enum DdcRequest {
    Delta(i32),
    Set(u32),
}

pub async fn run(cb: EventFn) {
    let _ = CALLBACK.set(cb);

    if has_backlight() {
        run_backlight(cb).await;
    } else {
        run_ddc(cb).await;
    }
}

fn has_backlight() -> bool {
    fs::read_dir("/sys/class/backlight")
        .map(|mut entries| entries.next().is_some())
        .unwrap_or(false)
}

async fn run_backlight(cb: EventFn) {
    loop {
        match Brightness::connect().await {
            Ok(service) => {
                *BACKLIGHT.lock().unwrap() = Some(service.clone());
                let mut updates = Box::pin(service.updates());
                while let Some(Some(data)) = updates.next().await {
                    *BACKLIGHT_MAX.lock().unwrap() = data.max;
                    emit(cb, data.current, data.max, false);
                }
            }
            Err(err) => log::warn!("brightness: {err:#}"),
        }
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
}

async fn run_ddc(cb: EventFn) {
    let bus = tokio::task::spawn_blocking(detect_bus).await.ok().flatten();

    let Some(bus) = bus else {
        log::info!("brightness: no backlight and no DDC display");
        return;
    };
    log::info!("brightness: using DDC on i2c-{bus}");
    let _ = DDC_BUS.set(bus.clone());

    let reading = tokio::task::spawn_blocking({
        let bus = bus.clone();
        move || read_ddc(&bus)
    })
    .await
    .ok()
    .flatten();
    if let Some((value, max)) = reading {
        let _ = DDC_MAX.set(max);
        emit(cb, value, max, true);
    }

    let (tx, mut rx) = mpsc::channel::<DdcRequest>(32);
    let _ = DDC_TX.set(tx);

    let mut last_write: Option<tokio::time::Instant> = None;

    while let Some(first) = rx.recv().await {
        let mut delta = 0i32;
        let mut set = None;
        let mut collect = |request| match request {
            DdcRequest::Delta(steps) => delta += steps,
            DdcRequest::Set(value) => set = Some(value),
        };
        collect(first);

        // One display read and one write per burst: collect presses for a
        // fixed window instead of touching DDC for every key repeat.
        let deadline = tokio::time::Instant::now() + DDC_BATCH;
        while let Ok(Some(next)) = tokio::time::timeout_at(deadline, rx.recv()).await {
            collect(next);
        }

        // DDC stores brightness in the monitor's EEPROM. Never write more than
        // once a second, however fast the keys repeat.
        if let Some(last) = last_write {
            let elapsed = last.elapsed();
            if elapsed < DDC_INTERVAL {
                tokio::time::sleep(DDC_INTERVAL - elapsed).await;
            }
        }
        last_write = Some(tokio::time::Instant::now());

        let bus = bus.clone();
        let cached_max = DDC_MAX.get().copied();
        let result = tokio::task::spawn_blocking(move || {
            if let Some(value) = set {
                let max = cached_max.or_else(|| read_ddc(&bus).map(|(_, max)| max))?;
                let value = value.min(max);
                write_ddc(&bus, value)?;
                return Some((value, max));
            }

            let (current, max) = read_ddc(&bus)?;
            if max == 0 {
                return None;
            }
            let current_pct = ((f64::from(current) * 100.0) / f64::from(max)).round() as u32;
            let next_pct = snap_percent(current_pct, 5, delta);
            let value = ((f64::from(next_pct) * f64::from(max)) / 100.0).round() as u32;
            write_ddc(&bus, value)?;
            Some((value, max))
        })
        .await
        .ok()
        .flatten();

        if let Some((value, max)) = result {
            emit(cb, value, max, true);
        }
    }
}

pub async fn set(value: u32) {
    let service = BACKLIGHT.lock().unwrap().clone();
    if let Some(service) = service {
        let max = *BACKLIGHT_MAX.lock().unwrap();
        let min = backlight_min(max);
        let value = if max > 0 {
            value.clamp(min, max)
        } else {
            value
        };
        if let Err(err) = service.execute(BrightnessCommand(value)).await {
            log::warn!("brightness: {err:#}");
            return;
        }
        if let Some(cb) = CALLBACK.get() {
            emit(*cb, value, max, false);
        }
        return;
    }

    if let Some(tx) = DDC_TX.get() {
        let _ = tx.send(DdcRequest::Set(value)).await;
    }
}

pub async fn set_percent(percent: u32) {
    let pct = percent.min(100);
    let has_service = BACKLIGHT.lock().unwrap().is_some();
    if has_service {
        let max = *BACKLIGHT_MAX.lock().unwrap();
        if max == 0 {
            return;
        }
        let min = backlight_min(max);
        let value =
            min + ((f64::from(pct) * f64::from(max.saturating_sub(min))) / 100.0).round() as u32;
        set(value).await;
        return;
    }

    if let Some(bus) = DDC_BUS.get() {
        let cached_max = DDC_MAX.get().copied();
        let max = match cached_max {
            Some(max) => Some(max),
            None => {
                let bus = bus.clone();
                tokio::task::spawn_blocking(move || read_ddc(&bus).map(|(_, max)| max))
                    .await
                    .ok()
                    .flatten()
            }
        };
        if let Some(max) = max
            && let Some(tx) = DDC_TX.get()
        {
            let value = ((f64::from(pct) * f64::from(max)) / 100.0).round() as u32;
            let _ = tx.send(DdcRequest::Set(value)).await;
        }
    }
}

pub async fn adjust(up: bool) {
    let service = BACKLIGHT.lock().unwrap().clone();
    if let Some(service) = service {
        let max = *BACKLIGHT_MAX.lock().unwrap();
        if max == 0 {
            return;
        }
        let current = service.brightness().unwrap_or(0);
        let value = next_value(current, max, up);
        if let Err(err) = service.execute(BrightnessCommand(value)).await {
            log::warn!("brightness: {err:#}");
            return;
        }
        if let Some(cb) = CALLBACK.get() {
            emit(*cb, value, max, false);
        }
        return;
    }

    if let Some(tx) = DDC_TX.get() {
        let _ = tx.send(DdcRequest::Delta(if up { 1 } else { -1 })).await;
    }
}

fn backlight_min(max: u32) -> u32 {
    (max / 100).max(1)
}

fn snap_percent(current: u32, step: u32, delta: i32) -> u32 {
    let step = step.max(1);
    if delta >= 0 {
        ((current / step) + delta.unsigned_abs())
            .saturating_mul(step)
            .min(100)
    } else {
        let steps_down = delta.unsigned_abs().saturating_sub(1);
        (current.saturating_sub(1) / step)
            .saturating_sub(steps_down)
            .saturating_mul(step)
    }
}

fn next_value(current: u32, max: u32, up: bool) -> u32 {
    let min = backlight_min(max);
    if max <= min {
        return max;
    }
    let clamped = current.clamp(min, max);
    let current_pct = ((f64::from(clamped - min) * 100.0) / f64::from(max - min)).round() as u32;
    let next_pct = snap_percent(current_pct, 5, if up { 1 } else { -1 });
    min + ((f64::from(next_pct) * f64::from(max - min)) / 100.0).round() as u32
}

fn detect_bus() -> Option<String> {
    let output = Command::new("ddcutil")
        .args(["detect", "--brief"])
        .output()
        .ok()?;
    if !output.status.success() {
        return None;
    }
    let text = String::from_utf8_lossy(&output.stdout);
    text.lines().find_map(|line| {
        let bus = line.trim().strip_prefix("I2C bus:")?.trim();
        bus.rsplit("i2c-").next().map(str::to_owned)
    })
}

fn read_ddc(bus: &str) -> Option<(u32, u32)> {
    let output = Command::new("ddcutil")
        .args(["getvcp", "10", "--bus", bus, "--brief"])
        .output()
        .ok()?;
    if !output.status.success() {
        return None;
    }
    // VCP 10 C <current> <max>
    let text = String::from_utf8_lossy(&output.stdout);
    let tokens: Vec<&str> = text.split_whitespace().collect();
    let value = tokens.get(3)?.parse().ok()?;
    let max = tokens.get(4)?.parse().ok()?;
    Some((value, max))
}

fn write_ddc(bus: &str, value: u32) -> Option<()> {
    let status = Command::new("ddcutil")
        .args(["setvcp", "10", &value.to_string(), "--bus", bus])
        .status()
        .ok()?;
    status.success().then_some(())
}

fn emit(cb: EventFn, value: u32, max: u32, ddc: bool) {
    let message = Message {
        kind: "brightness",
        value,
        max,
        ddc,
    };
    let Ok(json) = serde_json::to_string(&message) else {
        return;
    };
    let Ok(json) = std::ffi::CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn snap_percent_aligns_to_step_multiples() {
        assert_eq!(snap_percent(63, 5, 1), 65);
        assert_eq!(snap_percent(65, 5, 1), 70);
        assert_eq!(snap_percent(63, 5, -1), 60);
        assert_eq!(snap_percent(60, 5, -1), 55);
        assert_eq!(snap_percent(63, 5, -2), 55);
        assert_eq!(snap_percent(0, 5, -1), 0);
        assert_eq!(snap_percent(100, 5, 1), 100);
    }
}
