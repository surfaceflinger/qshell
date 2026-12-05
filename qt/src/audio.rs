use std::{
    ffi::CString,
    sync::{Arc, Mutex},
    time::Duration,
};

use ashell_services::audio::{Audio, AudioCommand, AudioData, NORMAL_VOLUME};
use futures::StreamExt;
use serde::Serialize;

use crate::{EventFn, ipc};

pub fn volume_step() -> u32 {
    crate::config::get().volume_step
}

pub fn max_volume() -> u32 {
    crate::config::get().max_volume
}
#[derive(Serialize)]
struct Message {
    #[serde(rename = "type")]
    kind: &'static str,
    sink_volume: u32,
    sink_muted: bool,
    source_volume: u32,
    source_muted: bool,
    max_volume: u32,
    volume_step: u32,
}

static AUDIO: Mutex<Option<Audio>> = Mutex::new(None);

pub fn set_handle(audio: &Audio) {
    *AUDIO.lock().unwrap() = Some(audio.clone());
}

pub fn set_sink_volume(percent: u32) {
    execute_current(AudioCommand::SinkVolume(units(percent)));
}

pub fn set_sink_mute(mute: bool) {
    execute_current(AudioCommand::SetSinkMute(mute));
}

pub fn set_source_volume(percent: u32) {
    execute_current(AudioCommand::SourceVolume(units(percent)));
}

pub fn set_source_mute(mute: bool) {
    execute_current(AudioCommand::SetSourceMute(mute));
}

pub(crate) fn units(percent: u32) -> u32 {
    // Round up: PulseAudio truncates when reporting back, so a truncated
    // target would show one percent lower than the requested step.
    (NORMAL_VOLUME * percent.min(max_volume())).div_ceil(100)
}

fn execute_current(command: AudioCommand) {
    let audio = AUDIO.lock().unwrap().clone();
    if let Some(audio) = audio
        && let Err(err) = audio.execute(command)
    {
        log::warn!("audio command: {err:#}");
    }
}

pub async fn run(cb: EventFn) {
    loop {
        match Audio::connect().await {
            Ok(audio) => {
                set_handle(&audio);
                let state = Arc::new(Mutex::new(AudioData::default()));
                tokio::spawn(ipc::serve(audio.clone(), state.clone()));
                if let Err(err) = listen(audio, state, cb).await {
                    log::warn!("audio: {err:#}");
                }
            }
            Err(err) => log::warn!("audio connection: {err:#}"),
        }
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
}

async fn listen(audio: Audio, state: Arc<Mutex<AudioData>>, cb: EventFn) -> anyhow::Result<()> {
    let mut updates = Box::pin(audio.updates());

    while let Some(data) = updates.next().await {
        emit(cb, &data);
        *state.lock().unwrap() = data;
    }
    anyhow::bail!("audio updates ended")
}

fn emit(cb: EventFn, data: &AudioData) {
    let sink = data.active_sink();
    let message = Message {
        kind: "audio",
        sink_volume: sink.map_or(0, |sink| sink.volume * 100 / NORMAL_VOLUME),
        sink_muted: sink.is_some_and(|sink| sink.is_mute),
        source_volume: data
            .active_source()
            .map_or(0, |source| source.volume * 100 / NORMAL_VOLUME),
        source_muted: data.active_source().is_some_and(|source| source.is_mute),
        max_volume: max_volume(),
        volume_step: volume_step(),
    };

    let Ok(json) = serde_json::to_string(&message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}
