use std::{env, ffi::CString, fs, path::PathBuf, sync::OnceLock};

use serde::Deserialize;

#[derive(Deserialize, Default)]
struct File {
    position: Option<String>,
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

#[derive(Deserialize, Clone)]
pub enum TempoLocation {
    Current,
    City(String),
    Coordinates(f32, f32),
}

#[derive(Deserialize, Default)]
struct MediaPlayer {
    #[serde(default)]
    menu_visualizer: bool,
    visualizer_framerate: Option<u32>,
}

#[derive(Deserialize, Default)]
struct Notifications {
    #[serde(default)]
    grouped: bool,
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

pub struct Config {
    pub success_color: Option<String>,
    pub warning_color: Option<String>,
    pub bottom: bool,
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
    pub media_menu_visualizer: bool,
    pub media_visualizer_framerate: u32,
    pub notifications_grouped: bool,
    pub tempo_weather_location: Option<TempoLocation>,
    pub tempo_weather_indicator: String,
    pub tempo_wind_speed_unit: Option<String>,
}

static CONFIG: OnceLock<Config> = OnceLock::new();
static JSON: OnceLock<CString> = OnceLock::new();

pub fn get() -> &'static Config {
    CONFIG.get_or_init(load)
}

fn load() -> Config {
    let file = config_path()
        .and_then(|path| fs::read_to_string(path).ok())
        .and_then(|text| toml::from_str::<File>(&text).ok())
        .unwrap_or_default();

    Config {
        success_color: file.appearance.success_color,
        warning_color: file.appearance.warning_color,
        bottom: file.position.as_deref() == Some("Bottom"),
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
        media_menu_visualizer: file.media_player.menu_visualizer,
        media_visualizer_framerate: file
            .media_player
            .visualizer_framerate
            .unwrap_or(30)
            .clamp(1, 144),
        notifications_grouped: file.notifications.grouped,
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

pub fn json() -> &'static CString {
    JSON.get_or_init(|| {
        let config = get();
        let json = serde_json::json!({
            "success_color": config.success_color,
            "warning_color": config.warning_color,
            "position_bottom": config.bottom,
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
            "media_menu_visualizer": config.media_menu_visualizer,
            "media_visualizer_framerate": config.media_visualizer_framerate,
            "notifications_grouped": config.notifications_grouped,
            "tempo_weather_indicator": config.tempo_weather_indicator,
            "tempo_has_weather": config.tempo_weather_location.is_some(),
        });
        CString::new(json.to_string()).unwrap_or_default()
    })
}
