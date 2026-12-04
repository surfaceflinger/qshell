use std::{ffi::CString, sync::Mutex, time::Duration};

use ashell_services::network::{
    AccessPointData, ActiveConnectionInfo, ConnectivityState, KnownConnection, Network,
    NetworkCommand, NetworkData, Redacted,
};
use futures::StreamExt;
use serde::Serialize;

use crate::EventFn;

static NETWORK: Mutex<Option<Network>> = Mutex::new(None);
static DATA: Mutex<Option<NetworkData>> = Mutex::new(None);

#[derive(Serialize)]
struct Message {
    #[serde(rename = "type")]
    kind: &'static str,
    available: bool,
    wifi_present: bool,
    wifi_enabled: bool,
    scanning: bool,
    connectivity: &'static str,
    active: Vec<Active>,
    networks: Vec<NetworkItem>,
    vpns: Vec<VpnItem>,
}

#[derive(Serialize)]
struct Active {
    name: String,
    kind: &'static str,
}

#[derive(Serialize)]
struct NetworkItem {
    ssid: String,
    strength: u8,
    known: bool,
    public: bool,
    working: bool,
}

#[derive(Serialize)]
struct VpnItem {
    name: String,
    active: bool,
}

#[derive(Serialize)]
struct PasswordMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    id: u64,
    ssid: String,
}

pub async fn run(cb: EventFn) {
    loop {
        match Network::connect().await {
            Ok(network) => {
                *NETWORK.lock().unwrap() = Some(network.clone());
                tokio::spawn(password_requests(network.clone(), cb));
                let mut updates = Box::pin(network.updates());
                while let Some(data) = updates.next().await {
                    emit(cb, data.as_ref());
                    *DATA.lock().unwrap() = data;
                }
            }
            Err(err) => log::warn!("network connection: {err:#}"),
        }
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
}

pub fn set_wifi(on: bool) {
    execute(NetworkCommand::SetWiFi(on));
}

pub fn scan() {
    execute(NetworkCommand::ScanNearByWiFi);
}

pub fn reply_password(id: u64, password: Option<String>) {
    let network = NETWORK.lock().unwrap().clone();
    if let Some(network) = network {
        network.reply_password_text(id, password);
    }
}

async fn password_requests(network: Network, cb: EventFn) {
    let mut requests = Box::pin(network.password_requests());
    while let Some(pending) = requests.next().await {
        for request in pending {
            emit_json(
                cb,
                &PasswordMessage {
                    kind: "wifi_password",
                    id: request.id.value(),
                    ssid: request.ssid,
                },
            );
        }
    }
}

pub fn connect(ssid: &str, password: Option<String>) {
    let Some(access_point) = access_point(ssid) else {
        log::warn!("network: no access point named {ssid:?}");
        return;
    };

    execute(NetworkCommand::SelectAccessPoint {
        access_point,
        password: password.map(Redacted::new),
        connect_once: false,
    });
}

pub fn disconnect(ssid: &str) {
    let Some(access_point) = access_point(ssid) else {
        log::warn!("network: no access point named {ssid:?}");
        return;
    };
    execute(NetworkCommand::DisconnectAccessPoint { access_point });
}

pub fn forget(ssid: &str) {
    let Some(access_point) = access_point(ssid) else {
        log::warn!("network: no access point named {ssid:?}");
        return;
    };
    execute(NetworkCommand::ForgetAccessPoint { access_point });
}

fn access_point(ssid: &str) -> Option<AccessPointData> {
    DATA.lock().unwrap().as_ref().and_then(|data| {
        data.wireless_access_points
            .iter()
            .find(|access_point| access_point.ssid == ssid)
            .cloned()
    })
}

pub fn toggle_vpn(name: &str) {
    let vpn = DATA.lock().unwrap().as_ref().and_then(|data| {
        data.known_connections
            .iter()
            .find_map(|connection| match connection {
                KnownConnection::Vpn(vpn) if vpn.name == name => Some(vpn.clone()),
                _ => None,
            })
    });

    let Some(vpn) = vpn else {
        log::warn!("network: no VPN named {name:?}");
        return;
    };

    execute(NetworkCommand::ToggleVpn(vpn));
}

fn execute(command: NetworkCommand) {
    let network = NETWORK.lock().unwrap().clone();
    if let Some(network) = network {
        crate::runtime().spawn(async move {
            if let Err(err) = network.execute(command).await {
                log::warn!("network: {err:#}");
            }
        });
    }
}

fn emit(cb: EventFn, data: Option<&NetworkData>) {
    let Some(data) = data else {
        emit_json(
            cb,
            &Message {
                kind: "network",
                available: false,
                wifi_present: false,
                wifi_enabled: false,
                scanning: false,
                connectivity: "unknown",
                active: Vec::new(),
                networks: Vec::new(),
                vpns: Vec::new(),
            },
        );
        return;
    };

    emit_json(
        cb,
        &Message {
            kind: "network",
            available: true,
            wifi_present: data.wifi_present,
            wifi_enabled: data.wifi_enabled,
            scanning: data.scanning_nearby_wifi,
            connectivity: match data.connectivity {
                ConnectivityState::Unknown => "unknown",
                ConnectivityState::None => "none",
                ConnectivityState::Portal => "portal",
                ConnectivityState::Loss => "loss",
                ConnectivityState::Full => "full",
            },
            active: data
                .active_connections
                .iter()
                .map(|connection| Active {
                    name: connection.name().to_owned(),
                    kind: match connection {
                        ActiveConnectionInfo::Wired { .. } => "wired",
                        ActiveConnectionInfo::WiFi { .. } => "wifi",
                        ActiveConnectionInfo::Vpn { .. } => "vpn",
                    },
                })
                .collect(),
            networks: data
                .wireless_access_points
                .iter()
                .map(|access_point| NetworkItem {
                    ssid: access_point.ssid.clone(),
                    strength: access_point.strength,
                    known: data.is_known_ssid(&access_point.ssid),
                    public: access_point.public,
                    working: access_point.working,
                })
                .collect(),
            vpns: data
                .known_connections
                .iter()
                .filter_map(|connection| match connection {
                    KnownConnection::Vpn(vpn) => Some(VpnItem {
                        name: vpn.name.clone(),
                        active: data.active_vpn(vpn).is_some(),
                    }),
                    KnownConnection::AccessPoint(_) => None,
                })
                .collect(),
        },
    );
}

fn emit_json(cb: EventFn, message: &impl Serialize) {
    let Ok(json) = serde_json::to_string(message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}
