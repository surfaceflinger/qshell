use std::{
    env,
    io::{BufRead, Write},
    path::{Path, PathBuf},
    sync::{Arc, Mutex},
    time::Duration,
};

use anyhow::{Context, Result, anyhow};
use ashell_services::audio::{Audio, AudioCommand, AudioData, NORMAL_VOLUME};
use tokio::{
    io::{AsyncBufReadExt, AsyncWriteExt, BufReader},
    net::{UnixListener, UnixStream},
};

use crate::{
    audio::{max_volume, volume_step},
    system,
};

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

pub async fn serve(audio: Audio, state: Arc<Mutex<AudioData>>) {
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
                tokio::spawn(handle(stream, audio.clone(), state.clone()));
            }
            Err(err) => {
                log::warn!("ipc accept: {err}");
                tokio::time::sleep(Duration::from_millis(200)).await;
            }
        }
    }
}

async fn handle(mut stream: UnixStream, audio: Audio, state: Arc<Mutex<AudioData>>) {
    let mut line = String::new();
    let read = tokio::time::timeout(
        Duration::from_secs(1),
        BufReader::new(&mut stream).read_line(&mut line),
    )
    .await;

    if !matches!(read, Ok(Ok(n)) if n > 0) {
        return;
    }

    let command = line.trim();
    let mut words = command.split_whitespace();
    let Some(name) = words.next() else {
        return;
    };

    let known = matches!(
        name,
        "volume-up"
            | "volume-down"
            | "volume-toggle-mute"
            | "microphone-toggle-mute"
            | "brightness-up"
            | "brightness-down"
            | "toggle-airplane-mode"
            | "toggle-idle-inhibitor"
    );
    if !known {
        let _ = stream
            .write_all(format!("error unknown command {command}\n").as_bytes())
            .await;
        return;
    }

    let _ = stream.write_all(b"ok\n").await;

    match name {
        "volume-up" => adjust(&audio, &state, true),
        "volume-down" => adjust(&audio, &state, false),
        "volume-toggle-mute" => execute(&audio, AudioCommand::ToggleSinkMute),
        "microphone-toggle-mute" => execute(&audio, AudioCommand::ToggleSourceMute),
        "toggle-airplane-mode" => system::toggle_airplane(),
        "toggle-idle-inhibitor" => system::toggle_idle(),
        "brightness-up" => crate::brightness::adjust(true).await,
        "brightness-down" => crate::brightness::adjust(false).await,
        _ => {}
    }
}

fn adjust(audio: &Audio, state: &Mutex<AudioData>, up: bool) {
    let sink = state.lock().unwrap().active_sink().cloned();
    let Some(sink) = sink else {
        return;
    };

    let current = sink.volume * 100 / NORMAL_VOLUME;
    let step = volume_step().max(1);
    let next = if up {
        ((current / step) + 1)
            .saturating_mul(step)
            .min(max_volume())
    } else {
        (current.saturating_sub(1) / step).saturating_mul(step)
    };

    execute(audio, AudioCommand::SinkVolume(crate::audio::units(next)));
}

fn execute(audio: &Audio, command: AudioCommand) {
    if let Err(err) = audio.execute(command) {
        log::warn!("audio command: {err:#}");
    }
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
