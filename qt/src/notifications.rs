use std::{
    collections::{HashMap, HashSet},
    ffi::CString,
    sync::{Arc, LazyLock, Mutex},
    time::UNIX_EPOCH,
};

use ashell_services::{
    notifications::{
        Notification, NotificationIcon, Notifications, NotificationsCommand, NotificationsConfig,
        Urgency,
    },
    xdg_icons::IconFile,
};
use base64::{Engine, engine::general_purpose::STANDARD};
use futures::StreamExt;
use serde::Serialize;

use crate::{EventFn, config};

type RgbaCache = HashMap<(u32, u64), Option<RgbaIconJson>>;

static NOTIFICATIONS: Mutex<Option<Notifications>> = Mutex::new(None);
static SNAPSHOT: Mutex<Vec<Arc<Notification>>> = Mutex::new(Vec::new());
static RGBA_CACHE: LazyLock<Mutex<RgbaCache>> = LazyLock::new(|| Mutex::new(HashMap::new()));

#[derive(Serialize)]
struct NotificationItem {
    id: u32,
    revision: u64,
    app_name: String,
    summary: String,
    body: String,
    urgency: &'static str,
    actions: Vec<NotificationAction>,
    icon: Option<String>,
    icon_rgba: Option<RgbaIconJson>,
    expire_timeout: i32,
    timestamp: u64,
}

#[derive(Clone, Serialize)]
struct RgbaIconJson {
    width: u32,
    height: u32,
    data: String,
}

#[derive(Serialize)]
struct NotificationAction {
    key: String,
    label: String,
}

#[derive(Serialize)]
struct NotificationsMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    items: Vec<NotificationItem>,
}

#[derive(Serialize)]
struct IpcNotificationItem<'a> {
    id: u32,
    app_name: &'a str,
    summary: &'a str,
    body: &'a str,
    urgency: &'static str,
    actions: Vec<NotificationAction>,
}

pub async fn run(cb: EventFn) {
    let mut cfg_rx = config::subscribe();
    let mut history_limit = cfg_rx.borrow_and_update().notifications_history_limit;

    loop {
        let daemon_config = NotificationsConfig {
            history_limit,
            blocklist: Vec::new(),
        };
        match Notifications::connect(daemon_config).await {
            Ok(notifications) => {
                *NOTIFICATIONS.lock().unwrap() = Some(notifications.clone());
                let mut updates = Box::pin(notifications.updates());
                loop {
                    tokio::select! {
                        item = updates.next() => match item {
                            Some(data) => {
                                *SNAPSHOT.lock().unwrap() = data.notifications.to_vec();
                                emit(cb, data.notifications.as_ref());
                            }
                            None => break,
                        },
                        changed = cfg_rx.changed() => {
                            if changed.is_err() {
                                return;
                            }
                            let next_limit = cfg_rx.borrow().notifications_history_limit;
                            if next_limit != history_limit {
                                history_limit = next_limit;
                                let next_cfg = NotificationsConfig {
                                    history_limit,
                                    blocklist: Vec::new(),
                                };
                                if let Err(err) = notifications
                                    .execute(NotificationsCommand::Configure(next_cfg))
                                    .await
                                {
                                    log::warn!("notifications: reconfigure: {err:#}");
                                }
                            }
                        }
                    }
                }
            }
            Err(err) => log::warn!("notifications: {err:#}"),
        }
        tokio::time::sleep(std::time::Duration::from_secs(2)).await;
    }
}

fn urgency_str(urgency: Urgency) -> &'static str {
    match urgency {
        Urgency::Low => "low",
        Urgency::Normal => "normal",
        Urgency::Critical => "critical",
    }
}

fn emit(cb: EventFn, notifications: &[Arc<Notification>]) {
    let live_keys: HashSet<(u32, u64)> = notifications.iter().map(|n| (n.id, n.revision)).collect();
    let mut cache = RGBA_CACHE.lock().unwrap();
    cache.retain(|key, _| live_keys.contains(key));

    let items = notifications
        .iter()
        .map(|notification| NotificationItem {
            id: notification.id,
            revision: notification.revision,
            app_name: notification.app_name.clone(),
            summary: notification.summary.clone(),
            body: notification.body.clone(),
            urgency: urgency_str(notification.urgency),
            actions: notification
                .action_pairs()
                .map(|(key, label)| NotificationAction {
                    key: key.to_string(),
                    label: label.to_string(),
                })
                .collect(),
            icon: icon_path(notification.icon.as_ref()),
            icon_rgba: cache
                .entry((notification.id, notification.revision))
                .or_insert_with(|| icon_rgba(notification.icon.as_ref()))
                .clone(),
            expire_timeout: notification.expire_timeout,
            timestamp: notification
                .timestamp
                .duration_since(UNIX_EPOCH)
                .map(|duration| duration.as_secs())
                .unwrap_or_default(),
        })
        .collect();
    drop(cache);

    let Ok(json) = serde_json::to_string(&NotificationsMessage {
        kind: "notifications",
        items,
    }) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}

fn icon_path(icon: Option<&NotificationIcon>) -> Option<String> {
    match icon? {
        NotificationIcon::File(IconFile::Image(path))
        | NotificationIcon::File(IconFile::Svg(path)) => Some(path.to_string_lossy().into_owned()),
        NotificationIcon::Rgba { .. } => None,
    }
}

fn icon_rgba(icon: Option<&NotificationIcon>) -> Option<RgbaIconJson> {
    const MAX_DIM: u32 = 64;
    let NotificationIcon::Rgba {
        width,
        height,
        pixels,
    } = icon?
    else {
        return None;
    };
    let width = *width;
    let height = *height;
    if width == 0 || height == 0 {
        return None;
    }
    let expected = (width as usize)
        .checked_mul(height as usize)
        .and_then(|px| px.checked_mul(4))?;
    if pixels.len() < expected {
        return None;
    }
    if width <= MAX_DIM && height <= MAX_DIM {
        return Some(RgbaIconJson {
            width,
            height,
            data: STANDARD.encode(&pixels[..expected]),
        });
    }
    let (dst_w, dst_h) = if width >= height {
        (
            MAX_DIM,
            ((u64::from(height) * u64::from(MAX_DIM)) / u64::from(width)).max(1) as u32,
        )
    } else {
        (
            ((u64::from(width) * u64::from(MAX_DIM)) / u64::from(height)).max(1) as u32,
            MAX_DIM,
        )
    };
    let mut scaled = vec![0u8; (dst_w as usize) * (dst_h as usize) * 4];
    for dy in 0..dst_h {
        let sy = (u64::from(dy) * u64::from(height)) / u64::from(dst_h);
        for dx in 0..dst_w {
            let sx = (u64::from(dx) * u64::from(width)) / u64::from(dst_w);
            let src_off = ((sy as usize) * (width as usize) + (sx as usize)) * 4;
            let dst_off = ((dy as usize) * (dst_w as usize) + (dx as usize)) * 4;
            scaled[dst_off..dst_off + 4].copy_from_slice(&pixels[src_off..src_off + 4]);
        }
    }
    Some(RgbaIconJson {
        width: dst_w,
        height: dst_h,
        data: STANDARD.encode(&scaled),
    })
}

pub fn list_json() -> String {
    let snapshot = SNAPSHOT.lock().unwrap();
    let items: Vec<IpcNotificationItem<'_>> = snapshot
        .iter()
        .map(|n| IpcNotificationItem {
            id: n.id,
            app_name: &n.app_name,
            summary: &n.summary,
            body: &n.body,
            urgency: urgency_str(n.urgency),
            actions: n
                .action_pairs()
                .map(|(key, label)| NotificationAction {
                    key: key.to_string(),
                    label: label.to_string(),
                })
                .collect(),
        })
        .collect();
    serde_json::to_string(&items).unwrap_or_else(|_| "[]".into())
}

pub fn clear_by_id(id: u32) {
    let revision = SNAPSHOT
        .lock()
        .unwrap()
        .iter()
        .find(|n| n.id == id)
        .map(|n| n.revision);
    if let Some(revision) = revision {
        invoke(id, revision, None);
    }
}

pub fn invoke_ipc(id: Option<u32>, action: String) {
    let target = {
        let snapshot = SNAPSHOT.lock().unwrap();
        match id {
            Some(id) => snapshot
                .iter()
                .find(|n| n.id == id)
                .map(|n| (n.id, n.revision)),
            None => snapshot
                .iter()
                .find(|n| n.action_pairs().any(|(key, _)| key == action))
                .map(|n| (n.id, n.revision)),
        }
    };
    if let Some((target_id, revision)) = target {
        invoke(target_id, revision, Some(action));
    }
}

pub fn invoke(id: u32, revision: u64, action: Option<String>) {
    crate::runtime().spawn(async move {
        let notifications = NOTIFICATIONS.lock().unwrap().clone();
        if let Some(notifications) = notifications
            && let Err(err) = notifications.invoke(id, revision, action).await
        {
            log::warn!("notifications: invoke {id}: {err:#}");
        }
    });
}

pub fn dismiss_all() {
    crate::runtime().spawn(async move {
        let notifications = NOTIFICATIONS.lock().unwrap().clone();
        if let Some(notifications) = notifications
            && let Err(err) = notifications
                .execute(NotificationsCommand::DismissAll)
                .await
        {
            log::warn!("notifications: dismiss all: {err:#}");
        }
    });
}

pub fn dismiss_app(app_name: String) {
    crate::runtime().spawn(async move {
        let notifications = NOTIFICATIONS.lock().unwrap().clone();
        if let Some(notifications) = notifications
            && let Err(err) = notifications
                .execute(NotificationsCommand::DismissApp(app_name))
                .await
        {
            log::warn!("notifications: dismiss app: {err:#}");
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn downsamples_large_rgba_icons() {
        let pixels = vec![42u8; 128 * 64 * 4];
        let icon = NotificationIcon::Rgba {
            width: 128,
            height: 64,
            pixels: pixels.into(),
        };
        let encoded = icon_rgba(Some(&icon)).expect("encoded rgba icon");
        assert_eq!(encoded.width, 64);
        assert_eq!(encoded.height, 32);
        let decoded = STANDARD.decode(encoded.data).expect("valid base64");
        assert_eq!(decoded.len(), 64 * 32 * 4);
    }
}
