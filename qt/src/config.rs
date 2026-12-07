use std::{
    env,
    ffi::CString,
    fs,
    path::{Path, PathBuf},
    sync::{Arc, LazyLock, OnceLock, RwLock},
    time::Duration,
};

use anyhow::{Context, Result, anyhow};
use futures::StreamExt;
use inotify::{EventMask, Inotify, WatchMask};
use serde::Deserialize;
use tokio::sync::watch;

use crate::EventFn;

#[derive(Deserialize, Default)]
struct File {
    position: Option<String>,
    enable_esc_key: Option<bool>,
    #[serde(default)]
    appearance: Appearance,
    #[serde(default)]
    media_player: MediaPlayer,
    #[serde(default)]
    notifications: Notifications,
    #[serde(default)]
    settings: Settings,
    #[serde(default)]
    tempo: Tempo,
}

#[derive(Deserialize, Default)]
struct Tempo {
    weather_location: Option<TempoLocation>,
    weather_indicator: Option<String>,
    wind_speed_unit: Option<String>,
}

#[derive(Deserialize, Clone, PartialEq)]
pub enum TempoLocation {
    Current,
    City(String),
    Coordinates(f32, f32),
}

#[derive(Deserialize, Default)]
struct MediaPlayer {
    indicator_format: Option<String>,
    indicator_fields: Option<Vec<String>>,
    max_text_length: Option<usize>,
    #[serde(default)]
    menu_visualizer: bool,
    visualizer_framerate: Option<u32>,
}

#[derive(Deserialize, Default)]
struct Notifications {
    #[serde(default)]
    grouped: bool,
    history_limit: Option<usize>,
}

#[derive(Deserialize, Default)]
struct Appearance {
    success_color: Option<String>,
    warning_color: Option<String>,
}

#[derive(Deserialize, Default)]
struct Settings {
    lock_cmd: Option<String>,
    suspend_cmd: Option<String>,
    logout_cmd: Option<String>,
    reboot_cmd: Option<String>,
    shutdown_cmd: Option<String>,
    wifi_more_cmd: Option<String>,
    vpn_more_cmd: Option<String>,
    bluetooth_more_cmd: Option<String>,
    audio_sinks_more_cmd: Option<String>,
    max_volume: Option<u8>,
    volume_step: Option<u8>,
}

#[derive(Clone, PartialEq)]
pub struct Config {
    pub success_color: Option<String>,
    pub warning_color: Option<String>,
    pub bottom: bool,
    pub enable_esc_key: bool,
    pub max_volume: u32,
    pub volume_step: u32,
    pub lock_cmd: Option<String>,
    pub suspend_cmd: String,
    pub logout_cmd: String,
    pub reboot_cmd: String,
    pub shutdown_cmd: String,
    pub wifi_more_cmd: Option<String>,
    pub vpn_more_cmd: Option<String>,
    pub bluetooth_more_cmd: Option<String>,
    pub audio_sinks_more_cmd: Option<String>,
    pub media_indicator_format: String,
    pub media_indicator_fields: Vec<String>,
    pub media_max_text_length: usize,
    pub media_menu_visualizer: bool,
    pub media_visualizer_framerate: u32,
    pub notifications_grouped: bool,
    pub notifications_history_limit: usize,
    pub tempo_weather_location: Option<TempoLocation>,
    pub tempo_weather_indicator: String,
    pub tempo_wind_speed_unit: Option<String>,
}

static CONFIG: LazyLock<RwLock<Arc<Config>>> =
    LazyLock::new(|| RwLock::new(Arc::new(load_default_or_file())));
static WATCH: OnceLock<watch::Sender<Arc<Config>>> = OnceLock::new();
static INITIAL_JSON: OnceLock<CString> = OnceLock::new();

fn watch_sender() -> &'static watch::Sender<Arc<Config>> {
    WATCH.get_or_init(|| watch::channel(get()).0)
}

pub fn get() -> Arc<Config> {
    CONFIG.read().unwrap().clone()
}

pub fn subscribe() -> watch::Receiver<Arc<Config>> {
    watch_sender().subscribe()
}

pub fn reload(path: Option<PathBuf>) -> Result<(Arc<Config>, bool)> {
    let target = path
        .or_else(config_path)
        .ok_or_else(|| anyhow!("cannot determine config path"))?;
    let text = fs::read_to_string(&target).with_context(|| format!("read {}", target.display()))?;
    let file =
        toml::from_str::<File>(&text).with_context(|| format!("parse {}", target.display()))?;
    let next = Arc::new(from_file(file));
    let changed = {
        let mut guard = CONFIG.write().unwrap();
        if **guard == *next {
            false
        } else {
            *guard = next.clone();
            true
        }
    };
    if changed {
        let _ = watch_sender().send(next.clone());
    }
    Ok((next, changed))
}

fn load_default_or_file() -> Config {
    let file = config_path()
        .and_then(|path| fs::read_to_string(path).ok())
        .and_then(|text| toml::from_str::<File>(&text).ok())
        .unwrap_or_default();
    from_file(file)
}

fn from_file(file: File) -> Config {
    let fields = match file.media_player.indicator_fields {
        Some(list) if !list.is_empty() => list,
        _ => vec!["Artist".into(), "Title".into()],
    };

    Config {
        success_color: file.appearance.success_color,
        warning_color: file.appearance.warning_color,
        bottom: file.position.as_deref() == Some("Bottom"),
        enable_esc_key: file.enable_esc_key.unwrap_or(true),
        max_volume: u32::from(file.settings.max_volume.unwrap_or(100)).clamp(1, 200),
        volume_step: u32::from(file.settings.volume_step.unwrap_or(5)).clamp(1, 50),
        lock_cmd: file.settings.lock_cmd,
        suspend_cmd: file
            .settings
            .suspend_cmd
            .unwrap_or_else(|| "systemctl suspend".into()),
        logout_cmd: file
            .settings
            .logout_cmd
            .unwrap_or_else(|| "loginctl kill-user $(whoami)".into()),
        reboot_cmd: file
            .settings
            .reboot_cmd
            .unwrap_or_else(|| "systemctl reboot".into()),
        shutdown_cmd: file
            .settings
            .shutdown_cmd
            .unwrap_or_else(|| "shutdown now".into()),
        wifi_more_cmd: file.settings.wifi_more_cmd,
        vpn_more_cmd: file.settings.vpn_more_cmd,
        bluetooth_more_cmd: file.settings.bluetooth_more_cmd,
        audio_sinks_more_cmd: file.settings.audio_sinks_more_cmd,
        media_indicator_format: file
            .media_player
            .indicator_format
            .unwrap_or_else(|| "IconAndText".into()),
        media_indicator_fields: fields,
        media_max_text_length: file
            .media_player
            .max_text_length
            .unwrap_or(100)
            .clamp(1, 500),
        media_menu_visualizer: file.media_player.menu_visualizer,
        media_visualizer_framerate: file
            .media_player
            .visualizer_framerate
            .unwrap_or(30)
            .clamp(1, 144),
        notifications_grouped: file.notifications.grouped,
        notifications_history_limit: file
            .notifications
            .history_limit
            .unwrap_or(200)
            .clamp(1, 1000),
        tempo_weather_location: file.tempo.weather_location,
        tempo_weather_indicator: file
            .tempo
            .weather_indicator
            .unwrap_or_else(|| "IconAndTemperature".into()),
        tempo_wind_speed_unit: file.tempo.wind_speed_unit,
    }
}

fn config_path() -> Option<PathBuf> {
    let base = env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .or_else(|| env::var_os("HOME").map(|home| PathBuf::from(home).join(".config")))?;
    Some(base.join("ashell/config.toml"))
}

fn to_json_value(config: &Config, kind: Option<&'static str>) -> serde_json::Value {
    let mut value = serde_json::json!({
        "success_color": config.success_color,
        "warning_color": config.warning_color,
        "position_bottom": config.bottom,
        "enable_esc_key": config.enable_esc_key,
        "max_volume": config.max_volume,
        "volume_step": config.volume_step,
        "lock_cmd": config.lock_cmd,
        "suspend_cmd": config.suspend_cmd,
        "logout_cmd": config.logout_cmd,
        "reboot_cmd": config.reboot_cmd,
        "shutdown_cmd": config.shutdown_cmd,
        "wifi_more_cmd": config.wifi_more_cmd,
        "vpn_more_cmd": config.vpn_more_cmd,
        "bluetooth_more_cmd": config.bluetooth_more_cmd,
        "audio_sinks_more_cmd": config.audio_sinks_more_cmd,
        "media_indicator_format": config.media_indicator_format,
        "media_indicator_fields": config.media_indicator_fields,
        "media_max_text_length": config.media_max_text_length,
        "media_menu_visualizer": config.media_menu_visualizer,
        "media_visualizer_framerate": config.media_visualizer_framerate,
        "notifications_grouped": config.notifications_grouped,
        "tempo_weather_indicator": config.tempo_weather_indicator,
        "tempo_has_weather": config.tempo_weather_location.is_some(),
    });
    if let Some(kind) = kind {
        value["type"] = kind.into();
    }
    value
}

pub fn json() -> &'static CString {
    INITIAL_JSON.get_or_init(|| {
        let config = get();
        CString::new(to_json_value(&config, None).to_string()).unwrap_or_default()
    })
}

pub fn emit(cb: EventFn, config: &Config) {
    let Ok(json) = CString::new(to_json_value(config, Some("config")).to_string()) else {
        return;
    };
    cb(json.as_ptr());
}

pub async fn watch(cb: EventFn) {
    let Some(path) = config_path() else {
        return;
    };
    let Some(dir) = path.parent() else {
        return;
    };
    let Some(filename) = path.file_name().map(|name| name.to_os_string()) else {
        return;
    };
    if !dir.is_dir() {
        log::info!("config dir {} missing, hot reload idle", dir.display());
        return;
    }

    let inotify = match Inotify::init() {
        Ok(inotify) => inotify,
        Err(err) => {
            log::warn!("config watcher init: {err}");
            return;
        }
    };
    if let Err(err) = inotify.watches().add(
        dir,
        WatchMask::MODIFY | WatchMask::CLOSE_WRITE | WatchMask::MOVED_TO | WatchMask::CREATE,
    ) {
        log::warn!("config watcher add {}: {err}", dir.display());
        return;
    }

    let mut buffer = [0u8; 4096];
    let mut stream = match inotify.into_event_stream(&mut buffer) {
        Ok(stream) => stream,
        Err(err) => {
            log::warn!("config watcher stream: {err}");
            return;
        }
    };

    while let Some(event) = stream.next().await {
        let Ok(event) = event else {
            continue;
        };
        if event.mask.contains(EventMask::IGNORED) {
            log::info!("config dir {} watch removed", dir.display());
            break;
        }
        if event.name.as_deref() != Some(filename.as_os_str()) {
            continue;
        }
        tokio::time::sleep(Duration::from_millis(150)).await;
        // Drain any coalesced editor save events.
        while matches!(
            tokio::time::timeout(Duration::from_millis(10), stream.next()).await,
            Ok(Some(_))
        ) {}
        if Path::new(&path).exists() {
            match reload(None) {
                Ok((cfg, true)) => {
                    log::info!("reloaded {}", path.display());
                    emit(cb, &cfg);
                }
                Ok((_, false)) => {}
                Err(err) => log::warn!("config reload failed: {err:#}"),
            }
        }
    }
}
