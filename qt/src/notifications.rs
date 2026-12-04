use std::{ffi::CString, sync::Mutex, time::UNIX_EPOCH};

use ashell_services::{
    notifications::{
        Notification, NotificationIcon, Notifications, NotificationsCommand, NotificationsConfig,
        Urgency,
    },
    xdg_icons::IconFile,
};
use futures::StreamExt;
use serde::Serialize;

use crate::EventFn;

static NOTIFICATIONS: Mutex<Option<Notifications>> = Mutex::new(None);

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
    expire_timeout: i32,
    timestamp: u64,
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

pub async fn run(cb: EventFn) {
    let config = NotificationsConfig {
        history_limit: 10,
        blocklist: Vec::new(),
    };

    loop {
        match Notifications::connect(config.clone()).await {
            Ok(notifications) => {
                *NOTIFICATIONS.lock().unwrap() = Some(notifications.clone());
                let mut updates = Box::pin(notifications.updates());
                while let Some(data) = updates.next().await {
                    emit(cb, data.notifications.as_ref());
                }
            }
            Err(err) => log::warn!("notifications: {err:#}"),
        }
        tokio::time::sleep(std::time::Duration::from_secs(2)).await;
    }
}

fn emit(cb: EventFn, notifications: &[std::sync::Arc<Notification>]) {
    let items = notifications
        .iter()
        .map(|notification| NotificationItem {
            id: notification.id,
            revision: notification.revision,
            app_name: notification.app_name.clone(),
            summary: notification.summary.clone(),
            body: notification.body.clone(),
            urgency: match notification.urgency {
                Urgency::Low => "low",
                Urgency::Normal => "normal",
                Urgency::Critical => "critical",
            },
            actions: notification
                .action_pairs()
                .map(|(key, label)| NotificationAction {
                    key: key.to_string(),
                    label: label.to_string(),
                })
                .collect(),
            icon: icon_path(notification.icon.as_ref()),
            expire_timeout: notification.expire_timeout,
            timestamp: notification
                .timestamp
                .duration_since(UNIX_EPOCH)
                .map(|duration| duration.as_secs())
                .unwrap_or_default(),
        })
        .collect();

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
