use std::{ffi::CString, time::Duration};

use ashell_services::privacy::Privacy;
use futures::StreamExt;
use serde::Serialize;

use crate::EventFn;

#[derive(Serialize)]
struct Message {
    #[serde(rename = "type")]
    kind: &'static str,
    microphone: bool,
    webcam: bool,
    screen: bool,
}

pub async fn run(cb: EventFn) {
    loop {
        match Privacy::connect().await {
            Ok(privacy) => {
                let mut updates = Box::pin(privacy.updates());
                while let Some(data) = updates.next().await {
                    emit(cb, &data);
                }
            }
            Err(err) => log::warn!("privacy connection: {err:#}"),
        }
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
}

fn emit(cb: EventFn, data: &ashell_services::privacy::PrivacyData) {
    let message = Message {
        kind: "privacy",
        microphone: data.microphone_access(),
        webcam: data.webcam_access(),
        screen: data.screenshare_access(),
    };
    let Ok(json) = serde_json::to_string(&message) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}
