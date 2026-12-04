use std::{
    collections::HashMap,
    sync::{Mutex, OnceLock},
    time::{Duration, Instant},
};

use anyhow::Context;
use serde::Serialize;
use zbus::{Connection, OwnedVariant, Proxy, fdo::DBusProxy};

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
                    selected_service = chosen_service;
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
    let player = Proxy::new(connection, service, OBJECT_PATH, PLAYER_INTERFACE).await?;
    let root = Proxy::new(connection, service, OBJECT_PATH, ROOT_INTERFACE).await?;

    let status: String = player.get_property("PlaybackStatus").await?;
    let metadata: HashMap<String, OwnedVariant> = player.get_property("Metadata").await?;
    let identity: String = root
        .get_property("Identity")
        .await
        .unwrap_or_else(|_| service.to_string());
    let position: i64 = player.get_property("Position").await.unwrap_or(0);
    let length: i64 = metadata
        .get("mpris:length")
        .and_then(|value| value.clone().try_into().ok())
        .unwrap_or(0);

    Ok(PlayerData {
        service: service.to_string(),
        identity,
        title: metadata
            .get("xesam:title")
            .and_then(|value| value.clone().try_into().ok())
            .unwrap_or_default(),
        artists: metadata
            .get("xesam:artist")
            .and_then(|value| value.clone().try_into().ok())
            .map(|artists: Vec<String>| artists.join(", "))
            .unwrap_or_default(),
        album: metadata
            .get("xesam:album")
            .and_then(|value| value.clone().try_into().ok())
            .unwrap_or_default(),
        art_url: metadata
            .get("mpris:artUrl")
            .and_then(|value| value.clone().try_into().ok()),
        status: match status.as_str() {
            "Paused" => "paused",
            "Stopped" => "stopped",
            _ => "playing",
        },
        volume: player
            .get_property::<f64>("Volume")
            .await
            .ok()
            .map(|volume| (volume * 100.0).round().clamp(0.0, 100.0) as u8),
        position: position.max(0) as u64 / 1_000_000,
        length: length.max(0) as u64 / 1_000_000,
        can_control: player.get_property("CanControl").await.unwrap_or(false),
        can_go_next: player.get_property("CanGoNext").await.unwrap_or(false),
        can_go_previous: player.get_property("CanGoPrevious").await.unwrap_or(false),
    })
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
