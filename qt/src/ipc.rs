use std::{
    env,
    ffi::CString,
    io::{BufRead, Write},
    path::{Path, PathBuf},
    time::Duration,
};

use anyhow::{Context, Result, anyhow};
use serde::Serialize;
use tokio::{
    io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufReader},
    net::{UnixListener, UnixStream},
};

use crate::{EventFn, audio, brightness, config, mpris, notifications, system};

#[derive(Debug, PartialEq, Eq)]
enum Command {
    ToggleVisibility,
    SetVisibility(bool),
    VolumeUp,
    VolumeDown,
    VolumeToggleMute,
    VolumeSetMute(bool),
    MicrophoneUp,
    MicrophoneDown,
    MicrophoneToggleMute,
    MicrophoneSetMute(bool),
    BrightnessUp,
    BrightnessDown,
    BrightnessSet(u32),
    ToggleAirplaneMode,
    SetAirplaneMode(bool),
    ToggleIdleInhibitor,
    SetIdleInhibitor(bool),
    PowerProfile(String),
    MediaPlayPause,
    MediaNext,
    MediaPrevious,
    NotificationsClear { id: Option<u32> },
    NotificationsInvoke { id: Option<u32>, action: String },
    NotificationsList,
    LoadConfig(PathBuf),
}

#[derive(Debug, PartialEq, Eq)]
struct ParsedRequest {
    command: Command,
    no_osd: bool,
}

#[derive(Serialize)]
struct SuppressOsdEvent {
    #[serde(rename = "type")]
    kind: &'static str,
    ms: u64,
}

#[derive(Serialize)]
struct VisibilityEvent {
    #[serde(rename = "type")]
    kind: &'static str,
    #[serde(skip_serializing_if = "Option::is_none")]
    visible: Option<bool>,
}

pub fn client(command: &str) -> Result<()> {
    let path = socket_path()?;
    let mut stream = std::os::unix::net::UnixStream::connect(&path)
        .with_context(|| format!("connect to {} (is ashell running?)", path.display()))?;

    stream.write_all(format!("{command}\n").as_bytes())?;
    stream.shutdown(std::net::Shutdown::Write)?;

    let mut reply = String::new();
    std::io::BufReader::new(stream).read_line(&mut reply)?;

    let reply = reply.trim();
    if let Some(err) = reply.strip_prefix("error ") {
        return Err(anyhow!("{err}"));
    }
    if !reply.is_empty() {
        println!("{reply}");
    }
    Ok(())
}

pub async fn serve(cb: EventFn) {
    let path = match socket_path() {
        Ok(path) => path,
        Err(err) => {
            log::warn!("ipc: {err:#}");
            return;
        }
    };

    if UnixStream::connect(&path).await.is_ok() {
        log::info!("ipc: another instance owns {}", path.display());
        return;
    }

    let listener = match bind(&path).await {
        Ok(listener) => listener,
        Err(err) => {
            log::warn!("ipc: {err:#}");
            return;
        }
    };

    log::info!("ipc listening on {}", path.display());

    loop {
        match listener.accept().await {
            Ok((stream, _)) => {
                tokio::spawn(handle(stream, cb));
            }
            Err(err) => {
                log::warn!("ipc accept: {err}");
                tokio::time::sleep(Duration::from_millis(200)).await;
            }
        }
    }
}

async fn handle(mut stream: UnixStream, cb: EventFn) {
    let mut line = String::new();
    let read = {
        let mut reader = BufReader::new((&mut stream).take(4096));
        tokio::time::timeout(Duration::from_secs(1), reader.read_line(&mut line)).await
    };

    if !matches!(read, Ok(Ok(n)) if n > 0) {
        return;
    }

    let raw = line.trim();
    if raw.is_empty() {
        return;
    }

    let parsed = match parse_request(raw) {
        Ok(parsed) => parsed,
        Err(err) => {
            let _ = stream.write_all(format!("error {err}\n").as_bytes()).await;
            return;
        }
    };

    if matches!(parsed.command, Command::NotificationsList) {
        let json = notifications::list_json();
        let _ = stream.write_all(format!("{json}\n").as_bytes()).await;
        return;
    }

    if let Command::LoadConfig(path) = parsed.command {
        let reply = match config::reload(Some(path)) {
            Ok((cfg, changed)) => {
                if changed {
                    config::emit(cb, &cfg);
                }
                "ok\n".to_string()
            }
            Err(err) => format!("error {err:#}\n"),
        };
        let _ = stream.write_all(reply.as_bytes()).await;
        return;
    }

    let _ = stream.write_all(b"ok\n").await;

    let has_osd = matches!(
        parsed.command,
        Command::VolumeUp
            | Command::VolumeDown
            | Command::VolumeToggleMute
            | Command::VolumeSetMute(_)
            | Command::MicrophoneUp
            | Command::MicrophoneDown
            | Command::MicrophoneToggleMute
            | Command::MicrophoneSetMute(_)
            | Command::BrightnessUp
            | Command::BrightnessDown
            | Command::BrightnessSet(_)
            | Command::ToggleAirplaneMode
            | Command::SetAirplaneMode(_)
            | Command::ToggleIdleInhibitor
            | Command::SetIdleInhibitor(_)
    );
    if parsed.no_osd && has_osd {
        let ms = match parsed.command {
            Command::BrightnessUp | Command::BrightnessDown | Command::BrightnessSet(_) => 3000,
            _ => 800,
        };
        emit_event(
            cb,
            &SuppressOsdEvent {
                kind: "suppress_osd",
                ms,
            },
        );
    }

    match parsed.command {
        Command::ToggleVisibility => emit_event(
            cb,
            &VisibilityEvent {
                kind: "visibility",
                visible: None,
            },
        ),
        Command::SetVisibility(visible) => emit_event(
            cb,
            &VisibilityEvent {
                kind: "visibility",
                visible: Some(visible),
            },
        ),
        Command::VolumeUp => audio::adjust_sink(true),
        Command::VolumeDown => audio::adjust_sink(false),
        Command::VolumeToggleMute => audio::toggle_sink_mute(),
        Command::VolumeSetMute(mute) => audio::set_sink_mute(mute),
        Command::MicrophoneUp => audio::adjust_source(true),
        Command::MicrophoneDown => audio::adjust_source(false),
        Command::MicrophoneToggleMute => audio::toggle_source_mute(),
        Command::MicrophoneSetMute(mute) => audio::set_source_mute(mute),
        Command::BrightnessUp => brightness::adjust(true).await,
        Command::BrightnessDown => brightness::adjust(false).await,
        Command::BrightnessSet(pct) => brightness::set_percent(pct).await,
        Command::ToggleAirplaneMode => system::toggle_airplane(),
        Command::SetAirplaneMode(on) => system::set_airplane(on),
        Command::ToggleIdleInhibitor => system::toggle_idle(),
        Command::SetIdleInhibitor(on) => system::set_idle(on),
        Command::PowerProfile(profile) => {
            let _ = system::set_power_profile_name(&profile);
        }
        Command::MediaPlayPause => {
            if let Some(service) = mpris::active_service() {
                mpris::play_pause(service);
            }
        }
        Command::MediaNext => {
            if let Some(service) = mpris::active_service() {
                mpris::next(service);
            }
        }
        Command::MediaPrevious => {
            if let Some(service) = mpris::active_service() {
                mpris::previous(service);
            }
        }
        Command::NotificationsClear { id: Some(id) } => notifications::clear_by_id(id),
        Command::NotificationsClear { id: None } => notifications::dismiss_all(),
        Command::NotificationsInvoke { id, action } => notifications::invoke_ipc(id, action),
        Command::NotificationsList | Command::LoadConfig(_) => {}
    }
}

fn parse_request(input: &str) -> std::result::Result<ParsedRequest, String> {
    if let Some(rest) = input.strip_prefix("load-config")
        && (rest.is_empty() || rest.starts_with(char::is_whitespace))
    {
        let path = rest.trim();
        if path.is_empty() {
            return Err("load-config requires a file path".into());
        }
        return Ok(ParsedRequest {
            command: Command::LoadConfig(PathBuf::from(path)),
            no_osd: false,
        });
    }

    let mut tokens = Vec::new();
    let mut no_osd = false;
    for word in input.split_whitespace() {
        if word == "--no-osd" {
            no_osd = true;
        } else {
            tokens.push(word);
        }
    }
    let Some((&name, args)) = tokens.split_first() else {
        return Err("empty command".into());
    };

    if let Some(command) = match name {
        "toggle-visibility" => Some(Command::ToggleVisibility),
        "volume-up" => Some(Command::VolumeUp),
        "volume-down" => Some(Command::VolumeDown),
        "volume-toggle-mute" => Some(Command::VolumeToggleMute),
        "microphone-up" => Some(Command::MicrophoneUp),
        "microphone-down" => Some(Command::MicrophoneDown),
        "microphone-toggle-mute" => Some(Command::MicrophoneToggleMute),
        "brightness-up" => Some(Command::BrightnessUp),
        "brightness-down" => Some(Command::BrightnessDown),
        "toggle-airplane-mode" => Some(Command::ToggleAirplaneMode),
        "toggle-idle-inhibitor" => Some(Command::ToggleIdleInhibitor),
        "media-play-pause" => Some(Command::MediaPlayPause),
        "media-next" => Some(Command::MediaNext),
        "media-previous" => Some(Command::MediaPrevious),
        "notifications-list" => Some(Command::NotificationsList),
        _ => None,
    } {
        ensure_empty(name, args)?;
        return Ok(ParsedRequest { command, no_osd });
    }

    let command = match name {
        "set-visibility" => Command::SetVisibility(parse_bool_arg(name, args)?),
        "volume-set-mute" => Command::VolumeSetMute(parse_bool_arg(name, args)?),
        "microphone-set-mute" => Command::MicrophoneSetMute(parse_bool_arg(name, args)?),
        "brightness-set" => {
            if args.len() != 1 {
                return Err(format!("{name} requires <0..100>"));
            }
            let val: u32 = args[0]
                .parse()
                .map_err(|_| format!("invalid brightness '{}'", args[0]))?;
            if val > 100 {
                return Err("brightness must be 0..=100".into());
            }
            Command::BrightnessSet(val)
        }
        "set-airplane-mode" => Command::SetAirplaneMode(parse_bool_arg(name, args)?),
        "set-idle-inhibitor" => Command::SetIdleInhibitor(parse_bool_arg(name, args)?),
        "power-profile" => {
            if args.len() != 1 || !matches!(args[0], "power-saver" | "balanced" | "performance") {
                return Err("power-profile requires power-saver|balanced|performance".into());
            }
            Command::PowerProfile(args[0].to_string())
        }
        "notifications-clear" => {
            let (id, rest) = parse_id_flag(args)?;
            if !rest.is_empty() {
                return Err("unexpected arguments for notifications-clear".into());
            }
            Command::NotificationsClear { id }
        }
        "notifications-invoke" => {
            let (id, rest) = parse_id_flag(args)?;
            if rest.len() > 1 {
                return Err("notifications-invoke accepts at most one action key".into());
            }
            let action = rest.first().copied().unwrap_or("default").to_string();
            Command::NotificationsInvoke { id, action }
        }
        _ => return Err(format!("unknown command {input}")),
    };

    Ok(ParsedRequest { command, no_osd })
}

fn ensure_empty(name: &str, args: &[&str]) -> std::result::Result<(), String> {
    if args.is_empty() {
        Ok(())
    } else {
        Err(format!("unexpected argument '{}' for {name}", args[0]))
    }
}

fn parse_bool_arg(name: &str, args: &[&str]) -> std::result::Result<bool, String> {
    if args.len() != 1 {
        return Err(format!("{name} requires true|false"));
    }
    match args[0].to_ascii_lowercase().as_str() {
        "true" | "1" | "yes" | "on" => Ok(true),
        "false" | "0" | "no" | "off" => Ok(false),
        other => Err(format!("invalid boolean '{other}' for {name}")),
    }
}

fn parse_id_flag<'a>(args: &[&'a str]) -> std::result::Result<(Option<u32>, Vec<&'a str>), String> {
    let mut id = None;
    let mut rest = Vec::new();
    let mut idx = 0;
    while idx < args.len() {
        let arg = args[idx];
        if arg == "--id" {
            let Some(val) = args.get(idx + 1) else {
                return Err("--id requires a notification id".into());
            };
            id = Some(val.parse().map_err(|_| format!("invalid id '{val}'"))?);
            idx += 2;
        } else if let Some(val) = arg.strip_prefix("--id=") {
            id = Some(val.parse().map_err(|_| format!("invalid id '{val}'"))?);
            idx += 1;
        } else {
            rest.push(arg);
            idx += 1;
        }
    }
    Ok((id, rest))
}

fn emit_event(cb: EventFn, message: &impl Serialize) {
    let Ok(json) = serde_json::to_string(message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}

async fn bind(path: &Path) -> Result<UnixListener> {
    match UnixListener::bind(path) {
        Ok(listener) => Ok(listener),
        Err(err) if err.kind() == std::io::ErrorKind::AddrInUse => {
            std::fs::remove_file(path).with_context(|| format!("remove {}", path.display()))?;
            UnixListener::bind(path).with_context(|| format!("bind {}", path.display()))
        }
        Err(err) => Err(err).with_context(|| format!("bind {}", path.display())),
    }
}

fn socket_path() -> Result<PathBuf> {
    let dir =
        env::var_os("XDG_RUNTIME_DIR").ok_or_else(|| anyhow!("XDG_RUNTIME_DIR is not set"))?;
    Ok(PathBuf::from(dir).join("ashell.sock"))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_no_osd_and_boolean_commands() {
        assert_eq!(
            parse_request("volume-up --no-osd").unwrap(),
            ParsedRequest {
                command: Command::VolumeUp,
                no_osd: true,
            }
        );
        assert_eq!(
            parse_request("set-airplane-mode on").unwrap(),
            ParsedRequest {
                command: Command::SetAirplaneMode(true),
                no_osd: false,
            }
        );
        assert_eq!(
            parse_request("set-visibility false").unwrap(),
            ParsedRequest {
                command: Command::SetVisibility(false),
                no_osd: false,
            }
        );
    }

    #[test]
    fn parses_notifications_and_power_profile() {
        assert_eq!(
            parse_request("notifications-invoke --id 42 show-folder").unwrap(),
            ParsedRequest {
                command: Command::NotificationsInvoke {
                    id: Some(42),
                    action: "show-folder".into(),
                },
                no_osd: false,
            }
        );
        assert_eq!(
            parse_request("notifications-invoke").unwrap(),
            ParsedRequest {
                command: Command::NotificationsInvoke {
                    id: None,
                    action: "default".into(),
                },
                no_osd: false,
            }
        );
        assert_eq!(
            parse_request("power-profile performance").unwrap(),
            ParsedRequest {
                command: Command::PowerProfile("performance".into()),
                no_osd: false,
            }
        );
        assert!(parse_request("power-profile invalid").is_err());
        assert!(parse_request("brightness-set 101").is_err());
        assert!(parse_request("unknown-cmd").is_err());
        assert_eq!(
            parse_request("load-config /tmp/a  b/config.toml").unwrap(),
            ParsedRequest {
                command: Command::LoadConfig(PathBuf::from("/tmp/a  b/config.toml")),
                no_osd: false,
            }
        );
    }
}
