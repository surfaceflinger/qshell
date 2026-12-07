use std::{
    collections::HashMap,
    sync::{Mutex, OnceLock},
    time::{Duration, Instant},
};

use anyhow::Context;
use serde::Serialize;
use zbus::{
    Connection, OwnedVariant, Proxy,
    fdo::{DBusProxy, PropertiesProxy},
    names::InterfaceName,
};

use crate::EventFn;

const PLAYER_PREFIX: &str = "org.mpris.MediaPlayer2.";
const PLAYERCTLD: &str = "org.mpris.MediaPlayer2.playerctld";
const OBJECT_PATH: &str = "/org/mpris/MediaPlayer2";
const PLAYER_INTERFACE: &str = "org.mpris.MediaPlayer2.Player";
const ROOT_INTERFACE: &str = "org.mpris.MediaPlayer2";
const POLL_INTERVAL: Duration = Duration::from_millis(750);
const SWITCH_GRACE: Duration = Duration::from_millis(1200);

#[derive(Debug, Clone, PartialEq, Serialize)]
struct PlayerData {
    service: String,
    identity: String,
    title: String,
    artists: String,
    album: String,
    art_url: Option<String>,
    status: &'static str,
    volume: Option<u8>,
    position: u64,
    length: u64,
    can_control: bool,
    can_go_next: bool,
    can_go_previous: bool,
}

#[derive(Serialize)]
struct MediaMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    player: Option<PlayerData>,
}

static CONNECTION: OnceLock<Mutex<Option<Connection>>> = OnceLock::new();
static ACTIVE_SERVICE: Mutex<Option<String>> = Mutex::new(None);

pub fn active_service() -> Option<String> {
    ACTIVE_SERVICE.lock().unwrap().clone()
}

fn connection_slot() -> &'static Mutex<Option<Connection>> {
    CONNECTION.get_or_init(|| Mutex::new(None))
}

async fn connection() -> anyhow::Result<Connection> {
    if let Some(connection) = connection_slot().lock().unwrap().clone() {
        return Ok(connection);
    }

    let connection = Connection::session().await?;
    *connection_slot().lock().unwrap() = Some(connection.clone());
    Ok(connection)
}

pub async fn run(cb: EventFn) {
    let mut last = None;
    let mut selected_service: Option<String> = None;
    let mut last_playing_at = Instant::now();

    loop {
        match read_players().await {
            Ok(players) => {
                if let Some(service) = selected_service.as_deref()
                    && let Some(player) = players.iter().find(|player| player.service == service)
                    && player.status == "playing"
                {
                    last_playing_at = Instant::now();
                }

                let chosen = choose_player(
                    &players,
                    selected_service.as_deref(),
                    last_playing_at.elapsed(),
                )
                .cloned();
                let chosen_service = chosen.as_ref().map(|player| player.service.clone());
                if chosen_service != selected_service {
                    selected_service = chosen_service.clone();
                    *ACTIVE_SERVICE.lock().unwrap() = chosen_service;
                    last_playing_at = Instant::now();
                }
                if chosen != last {
                    last = chosen.clone();
                    emit(cb, &chosen);
                }
            }
            Err(err) => log::debug!("mpris: {err:#}"),
        }
        tokio::time::sleep(POLL_INTERVAL).await;
    }
}

fn choose_player<'a>(
    players: &'a [PlayerData],
    selected_service: Option<&str>,
    since_last_playing: Duration,
) -> Option<&'a PlayerData> {
    let playing: Vec<&PlayerData> = players
        .iter()
        .filter(|player| player.status == "playing")
        .collect();

    if let Some(service) = selected_service
        && let Some(current) = players.iter().find(|player| player.service == service)
    {
        match current.status {
            "playing" => return Some(current),
            "paused" => {
                if playing.is_empty() {
                    return Some(current);
                }
                if since_last_playing < SWITCH_GRACE {
                    return Some(current);
                }
                return playing.first().copied();
            }
            _ => {
                if playing.is_empty() {
                    return Some(current);
                }
                return playing.first().copied();
            }
        }
    }

    playing
        .first()
        .copied()
        .or_else(|| players.iter().find(|player| player.status == "paused"))
        .or_else(|| players.first())
}

async fn read_players() -> anyhow::Result<Vec<PlayerData>> {
    let connection = connection().await?;
    let dbus = DBusProxy::new(&connection).await?;
    let names: Vec<String> = dbus
        .list_names()
        .await?
        .iter()
        .filter_map(|name| {
            let name = name.to_string();
            (name.starts_with(PLAYER_PREFIX) && name != PLAYERCTLD).then_some(name)
        })
        .collect();

    let mut players = Vec::new();
    for name in names {
        match read_player(&connection, &name).await {
            Ok(player) => players.push(player),
            Err(err) => log::debug!("mpris: skip {name}: {err:#}"),
        }
    }

    Ok(players)
}

async fn read_player(connection: &Connection, service: &str) -> anyhow::Result<PlayerData> {
    let props_proxy = PropertiesProxy::new(connection, service, OBJECT_PATH).await?;
    let player_iface = InterfaceName::from_static_str_unchecked(PLAYER_INTERFACE);
    let props: HashMap<String, OwnedVariant> = props_proxy.get_all(player_iface.clone()).await?;

    let status: String = prop_value(&props, "PlaybackStatus").context("PlaybackStatus")?;
    let metadata: HashMap<String, OwnedVariant> =
        prop_value(&props, "Metadata").unwrap_or_default();
    let identity: String = props_proxy
        .get(
            InterfaceName::from_static_str_unchecked(ROOT_INTERFACE),
            "Identity",
        )
        .await
        .ok()
        .and_then(|val| String::try_from(val).ok())
        .unwrap_or_else(|| service.to_string());
    let position: i64 = match prop_value(&props, "Position") {
        Some(pos) => pos,
        None => props_proxy
            .get(player_iface, "Position")
            .await
            .ok()
            .and_then(|val| i64::try_from(val).ok())
            .unwrap_or(0),
    };
    let length: u64 = metadata
        .get("mpris:length")
        .and_then(|value| {
            i64::try_from(value.clone())
                .ok()
                .map(|n| n.max(0) as u64)
                .or_else(|| u64::try_from(value.clone()).ok())
        })
        .unwrap_or(0);

    let artists = metadata
        .get("xesam:artist")
        .and_then(|value| {
            Vec::<String>::try_from(value.clone())
                .ok()
                .map(|list| list.join(", "))
                .or_else(|| String::try_from(value.clone()).ok())
        })
        .unwrap_or_default();

    Ok(PlayerData {
        service: service.to_string(),
        identity,
        title: metadata
            .get("xesam:title")
            .and_then(|value| String::try_from(value.clone()).ok())
            .unwrap_or_default(),
        artists,
        album: metadata
            .get("xesam:album")
            .and_then(|value| String::try_from(value.clone()).ok())
            .unwrap_or_default(),
        art_url: metadata
            .get("mpris:artUrl")
            .and_then(|value| String::try_from(value.clone()).ok()),
        status: match status.as_str() {
            "Playing" => "playing",
            "Paused" => "paused",
            _ => "stopped",
        },
        volume: prop_value::<f64>(&props, "Volume")
            .map(|volume| (volume * 100.0).round().clamp(0.0, 100.0) as u8),
        position: position.max(0) as u64 / 1_000_000,
        length: length / 1_000_000,
        can_control: prop_value(&props, "CanControl").unwrap_or(false),
        can_go_next: prop_value(&props, "CanGoNext").unwrap_or(false),
        can_go_previous: prop_value(&props, "CanGoPrevious").unwrap_or(false),
    })
}

fn prop_value<T>(props: &HashMap<String, OwnedVariant>, key: &str) -> Option<T>
where
    T: TryFrom<OwnedVariant>,
{
    props
        .get(key)
        .and_then(|value| T::try_from(value.clone()).ok())
}

fn emit(cb: EventFn, player: &Option<PlayerData>) {
    let Ok(json) = serde_json::to_string(&MediaMessage {
        kind: "media",
        player: player.clone(),
    }) else {
        return;
    };
    let Ok(json) = std::ffi::CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}

pub fn play_pause(service: String) {
    crate::runtime().spawn(async move {
        if let Err(err) = async {
            let connection = connection().await?;
            let player =
                Proxy::new(&connection, service.as_str(), OBJECT_PATH, PLAYER_INTERFACE).await?;
            player
                .call_method("PlayPause", &())
                .await
                .context("PlayPause")
        }
        .await
        {
            log::warn!("mpris: {err:#}");
        }
    });
}

pub fn next(service: String) {
    crate::runtime().spawn(async move {
        if let Err(err) = async {
            let connection = connection().await?;
            let player =
                Proxy::new(&connection, service.as_str(), OBJECT_PATH, PLAYER_INTERFACE).await?;
            player.call_method("Next", &()).await.context("Next")
        }
        .await
        {
            log::warn!("mpris: {err:#}");
        }
    });
}

pub fn previous(service: String) {
    crate::runtime().spawn(async move {
        if let Err(err) = async {
            let connection = connection().await?;
            let player =
                Proxy::new(&connection, service.as_str(), OBJECT_PATH, PLAYER_INTERFACE).await?;
            player
                .call_method("Previous", &())
                .await
                .context("Previous")
        }
        .await
        {
            log::warn!("mpris: {err:#}");
        }
    });
}

pub fn set_volume(service: String, percent: u8) {
    crate::runtime().spawn(async move {
        if let Err(err) = async {
            let connection = connection().await?;
            let player =
                Proxy::new(&connection, service.as_str(), OBJECT_PATH, PLAYER_INTERFACE).await?;
            player
                .set_property("Volume", f64::from(percent) / 100.0)
                .await
                .context("SetVolume")
        }
        .await
        {
            log::warn!("mpris: {err:#}");
        }
    });
}

pub fn raise(service: String) {
    crate::runtime().spawn(async move {
        if let Err(err) = async {
            let connection = connection().await?;
            let root = Proxy::new(&connection, service, OBJECT_PATH, ROOT_INTERFACE).await?;
            root.call_method("Raise", &()).await.context("Raise")
        }
        .await
        {
            log::warn!("mpris: {err:#}");
        }
    });
}
