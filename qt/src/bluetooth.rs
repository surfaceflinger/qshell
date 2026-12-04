use std::{ffi::CString, sync::Mutex, time::Duration};

use ashell_services::bluetooth::{Bluetooth, BluetoothCommand, BluetoothData, BluetoothState};
use futures::StreamExt;
use serde::Serialize;

use crate::EventFn;

static BLUETOOTH: Mutex<Option<Bluetooth>> = Mutex::new(None);
static DATA: Mutex<Option<BluetoothData>> = Mutex::new(None);

#[derive(Serialize)]
struct Message {
    #[serde(rename = "type")]
    kind: &'static str,
    available: bool,
    powered: bool,
    discovering: bool,
    devices: Vec<Device>,
}

#[derive(Serialize)]
struct Device {
    name: String,
    path: String,
    connected: bool,
    paired: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    battery: Option<u8>,
}

pub async fn run(cb: EventFn) {
    loop {
        match Bluetooth::connect().await {
            Ok(bluetooth) => {
                *BLUETOOTH.lock().unwrap() = Some(bluetooth.clone());
                let mut updates = Box::pin(bluetooth.updates());
                while let Some(data) = updates.next().await {
                    emit(cb, &data);
                    *DATA.lock().unwrap() = Some(data);
                }
            }
            Err(err) => log::warn!("bluetooth connection: {err:#}"),
        }
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
}

pub fn set_powered(on: bool) {
    execute(BluetoothCommand::SetPowered(on));
}

pub fn scan() {
    execute(BluetoothCommand::StartDiscovery);
}

pub fn connect(path: &str) {
    let device = DATA.lock().unwrap().as_ref().and_then(|data| {
        data.devices
            .iter()
            .find(|device| device.path.to_string() == path)
            .cloned()
    });

    let Some(device) = device else {
        log::warn!("bluetooth: no device at {path}");
        return;
    };

    if device.connected {
        execute(BluetoothCommand::DisconnectDevice(device.path));
    } else if device.paired {
        execute(BluetoothCommand::ConnectDevice(device.path));
    } else {
        execute(BluetoothCommand::PairDevice(device.path));
    }
}

pub fn forget(path: &str) {
    let device = DATA.lock().unwrap().as_ref().and_then(|data| {
        data.devices
            .iter()
            .find(|device| device.path.to_string() == path)
            .cloned()
    });

    let Some(device) = device else {
        log::warn!("bluetooth: no device at {path}");
        return;
    };
    execute(BluetoothCommand::RemoveDevice(device.path));
}

fn execute(command: BluetoothCommand) {
    let bluetooth = BLUETOOTH.lock().unwrap().clone();
    if let Some(bluetooth) = bluetooth {
        crate::runtime().spawn(async move {
            if let Err(err) = bluetooth.execute(command).await {
                log::warn!("bluetooth: {err:#}");
            }
        });
    }
}

fn emit(cb: EventFn, data: &BluetoothData) {
    let message = Message {
        kind: "bluetooth",
        available: data.state != BluetoothState::Unavailable,
        powered: data.state == BluetoothState::Active,
        discovering: data.discovering,
        devices: data
            .devices
            .iter()
            .map(|device| Device {
                name: device.name.clone(),
                path: device.path.to_string(),
                connected: device.connected,
                paired: device.paired,
                battery: device.battery,
            })
            .collect(),
    };

    let Ok(json) = serde_json::to_string(&message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}
