use std::{ffi::CString, sync::Mutex};

use ashell_services::tray::{ItemStatus, Tray, TrayIcon, TrayItem, dbus::Layout};
use base64::{Engine, engine::general_purpose::STANDARD};
use serde::Serialize;

use crate::EventFn;

static TRAY: Mutex<Option<Tray>> = Mutex::new(None);

#[derive(Serialize)]
struct TrayMessage {
    #[serde(rename = "type")]
    kind: &'static str,
    items: Vec<TrayItemJson>,
}

#[derive(Serialize)]
struct TrayItemJson {
    name: String,
    title: String,
    status: &'static str,
    icon: Option<IconJson>,
    attention_icon: Option<IconJson>,
    menu: Option<Vec<MenuJson>>,
}

#[derive(Serialize)]
#[serde(tag = "kind", rename_all = "lowercase")]
enum IconJson {
    File {
        path: String,
        symbolic: bool,
    },
    Pixmap {
        width: u32,
        height: u32,
        data: String,
    },
}

#[derive(Serialize)]
struct MenuJson {
    id: i32,
    label: Option<String>,
    #[serde(rename = "type")]
    kind: Option<String>,
    visible: Option<bool>,
    enabled: Option<bool>,
    #[serde(rename = "children-display")]
    children_display: Option<String>,
    #[serde(rename = "toggle-type")]
    toggle_type: Option<String>,
    #[serde(rename = "toggle-state")]
    toggle_state: Option<i32>,
    children: Vec<MenuJson>,
}

pub async fn run(cb: EventFn) {
    let tray = Tray::new();
    *TRAY.lock().unwrap() = Some(tray.clone());
    let mut updates = tray.updates();

    while updates.changed().await.is_ok() {
        let items = updates.borrow_and_update().clone();
        emit(cb, &items);
    }
}

pub fn activate(name: String) {
    crate::runtime().spawn(async move {
        let tray = TRAY.lock().unwrap().clone();
        if let Some(tray) = tray
            && let Err(err) = tray.activate(&name).await
        {
            log::warn!("tray: activate {name}: {err:#}");
        }
    });
}

pub fn menu(name: String, id: i32) {
    crate::runtime().spawn(async move {
        let tray = TRAY.lock().unwrap().clone();
        if let Some(tray) = tray
            && let Err(err) = tray.menu_selected(&name, id).await
        {
            log::warn!("tray: menu {name} {id}: {err:#}");
        }
    });
}

fn emit(cb: EventFn, items: &[TrayItem]) {
    let items = items
        .iter()
        .map(|item| TrayItemJson {
            name: item.name.clone(),
            title: item.title.clone(),
            status: match item.status {
                ItemStatus::Passive => "passive",
                ItemStatus::Active => "active",
                ItemStatus::NeedsAttention => "attention",
            },
            icon: item.icon.as_ref().map(icon_json),
            attention_icon: item.attention_icon.as_ref().map(icon_json),
            menu: item
                .menu
                .as_ref()
                .map(|layout| layout.2.iter().map(menu_json).collect::<Vec<_>>()),
        })
        .collect();

    let Ok(json) = serde_json::to_string(&TrayMessage {
        kind: "tray",
        items,
    }) else {
        return;
    };
    let Ok(json) = CString::new(json) else {
        return;
    };
    cb(json.as_ptr());
}

fn icon_json(icon: &TrayIcon) -> IconJson {
    match icon {
        TrayIcon::File(file) => {
            let path = match file {
                ashell_services::xdg_icons::IconFile::Image(path)
                | ashell_services::xdg_icons::IconFile::Svg(path) => path,
            };
            IconJson::File {
                path: path.to_string_lossy().into_owned(),
                symbolic: file.is_symbolic(),
            }
        }
        TrayIcon::Pixmap {
            width,
            height,
            rgba,
        } => IconJson::Pixmap {
            width: *width,
            height: *height,
            data: STANDARD.encode(rgba),
        },
    }
}

fn menu_json(layout: &Layout) -> MenuJson {
    MenuJson {
        id: layout.0,
        label: layout.1.label.clone(),
        kind: layout.1.type_.clone(),
        visible: layout.1.visible,
        enabled: layout.1.enabled,
        children_display: layout.1.children_display.clone(),
        toggle_type: layout.1.toggle_type.clone(),
        toggle_state: layout.1.toggle_state,
        children: layout.2.iter().map(menu_json).collect(),
    }
}
