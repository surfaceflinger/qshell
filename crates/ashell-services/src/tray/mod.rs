//! The StatusNotifierItem host. The service owns
//! `org.kde.StatusNotifierWatcher` when no other host provides it, loads the
//! registered items and watches their icons, status and D-Bus menus.
//! `Tray::updates()` reports the visible items as a snapshot after every
//! change; menu clicks and activation go back through the same proxies.

use crate::xdg_icons::{self, IconFile};
use dbus::{
    DBusMenuProxy, Layout, StatusNotifierItemProxy, StatusNotifierWatcher,
    StatusNotifierWatcherProxy,
};
use futures::{
    FutureExt, Stream, StreamExt,
    future::{self, BoxFuture, Either, select},
    stream::{
        self, AbortHandle, Aborted, BoxStream, FuturesUnordered, SelectAll, abortable, select_all,
    },
};
use log::{debug, info, trace, warn};
use std::{
    collections::HashMap,
    path::Path,
    sync::{
        Arc, Mutex,
        atomic::{AtomicU32, Ordering},
    },
    time::{Duration, SystemTime, UNIX_EPOCH},
};
use tokio::sync::watch;
use zbus::{
    fdo::{RequestNameFlags, RequestNameReply},
    names::UniqueName,
};

pub mod dbus;
pub use dbus::LayoutProps;

/// Retry delays for an item that failed to load.
const ITEM_RETRY_DELAYS: [Duration; 3] = [
    Duration::from_millis(500),
    Duration::from_secs(2),
    Duration::from_secs(5),
];

/// Retry delay for a failed watcher connection or event stream.
const RETRY_DELAY: Duration = Duration::from_secs(5);

/// The object answered but has no such property.
fn is_missing_property(err: &zbus::Error) -> bool {
    matches!(
        err,
        zbus::Error::FDO(e) if matches!(
            **e,
            zbus::fdo::Error::UnknownProperty(_) | zbus::fdo::Error::InvalidArgs(_)
        )
    )
}

/// Menu paths clients use to say they have no dbusmenu.
fn is_no_menu_path(path: &str) -> bool {
    path.is_empty() || path == "/" || path == "/NO_DBUSMENU"
}

fn retry_delay(attempt: usize) -> Option<Duration> {
    ITEM_RETRY_DELAYS.get(attempt).copied()
}

/// Log the first failure of a streak at `warn`, later ones at `debug`.
fn failed(failing: &mut bool, message: std::fmt::Arguments) {
    if std::mem::replace(failing, true) {
        debug!("{message}");
    } else {
        warn!("{message}");
    }
}

/// No watcher owns the well-known name, so waiting for an owner change is
/// better than polling.
fn is_no_watcher(err: &anyhow::Error) -> bool {
    matches!(
        err.downcast_ref::<zbus::Error>(),
        Some(zbus::Error::FDO(e)) if matches!(
            **e,
            zbus::fdo::Error::ServiceUnknown(_) | zbus::fdo::Error::NameHasNoOwner(_)
        )
    )
}

/// Where a tray icon's pixels come from.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum TrayIcon {
    /// An icon file resolved from `IconName` or `IconThemePath`.
    File(IconFile),
    /// `IconPixmap` pixels, converted to RGBA, 8 bits per channel.
    Pixmap {
        width: u32,
        height: u32,
        rgba: Arc<[u8]>,
    },
}

fn pixmap_to_icon(icons: Vec<dbus::Icon>) -> Option<TrayIcon> {
    icons
        .into_iter()
        .filter(|i| {
            // SNI clients sometimes return entries with zero dimensions or a
            // bytes payload that doesn't match width*height*4 (e.g. when only
            // IconName is populated). Drop those up front.
            if i.width <= 0 || i.height <= 0 {
                debug!(
                    "unable to convert pixmap to icon: invalid dimensions {}x{}",
                    i.width, i.height
                );
                return false;
            }
            let expected = (i.width as usize)
                .checked_mul(i.height as usize)
                .and_then(|v| v.checked_mul(4));

            if Some(i.bytes.len()) != expected {
                debug!(
                    "pixmap byte mismatch ({}x{} expected {:?} bytes, got {})",
                    i.width,
                    i.height,
                    expected,
                    i.bytes.len()
                );
                return false;
            }

            true
        })
        .max_by_key(|i| {
            trace!("tray icon w {}, h {}", i.width, i.height);
            (i.width, i.height)
        })
        .map(|mut i| {
            // The wire format is ARGB in network byte order.
            for pixel in i.bytes.as_chunks_mut::<4>().0 {
                pixel.rotate_left(1);
            }
            TrayIcon::Pixmap {
                width: i.width as u32,
                height: i.height as u32,
                rgba: Arc::from(i.bytes),
            }
        })
}

async fn current_icon_from_proxy(item_proxy: &StatusNotifierItemProxy<'_>) -> Option<TrayIcon> {
    // Exact IconName match beats IconPixmap per spec, while IconPixmap beats
    // fuzzy name matching so unknown names cannot shadow a valid pixmap.
    let name = item_proxy
        .icon_name()
        .await
        .ok()
        .filter(|name| !name.is_empty());
    if let Some(name) = name.as_deref()
        && let Some(icon) = exact_icon_from_name(name, &icon_theme_path(item_proxy).await)
    {
        return Some(icon);
    }
    if let Ok(icons) = item_proxy.icon_pixmap().await
        && let Some(icon) = pixmap_to_icon(icons)
    {
        return Some(icon);
    }
    name.as_deref()
        .and_then(xdg_icons::get_icon_from_name)
        .map(TrayIcon::File)
}

/// An absolute `IconName` path first, then the item's `IconThemePath`, then
/// an exact icon-theme match (no fuzzy or `.desktop` fallback).
fn exact_icon_from_name(name: &str, theme_path: &str) -> Option<TrayIcon> {
    xdg_icons::get_icon_from_file(Path::new(name))
        .or_else(|| xdg_icons::get_icon_from_theme_path(theme_path, name))
        .or_else(|| xdg_icons::theme_icon_path(name).map(IconFile::from_path))
        .map(TrayIcon::File)
}

/// `IconThemePath` is a KDE extension; empty when absent.
async fn icon_theme_path(item_proxy: &StatusNotifierItemProxy<'_>) -> String {
    item_proxy.icon_theme_path().await.unwrap_or_default()
}

async fn current_attention_icon_from_proxy(
    item_proxy: &StatusNotifierItemProxy<'_>,
) -> Option<TrayIcon> {
    if let Ok(icons) = item_proxy.attention_icon_pixmap().await
        && let Some(icon) = pixmap_to_icon(icons)
    {
        return Some(icon);
    }
    if let Some(name) = item_proxy.attention_icon_name().await.ok()
        && !name.is_empty()
    {
        let theme_path = icon_theme_path(item_proxy).await;
        if let Some(icon) = exact_icon_from_name(&name, &theme_path)
            .or_else(|| xdg_icons::get_icon_from_name(&name).map(TrayIcon::File))
        {
            return Some(icon);
        }
    }
    None
}

/// Runs `read` once per burst of `triggers`, and keeps draining them meanwhile:
/// zbus stops reading the socket, method replies included, while a signal stream
/// holds 64 unread messages.
fn coalesced_reads<T, Fut>(
    triggers: impl Stream<Item = ()> + Send + 'static,
    read: impl FnMut(()) -> Fut + Send + 'static,
) -> BoxStream<'static, T>
where
    T: Send + 'static,
    Fut: Future<Output = Option<T>> + Send + 'static,
{
    let (mut pending_read, reads) = futures::channel::mpsc::channel(0);
    let drain = triggers.filter_map(move |()| {
        // A full channel means a read is already queued.
        let _ = pending_read.try_send(());
        std::future::ready(None)
    });
    stream::select(drain, reads.filter_map(read)).boxed()
}

#[derive(Debug, Clone)]
pub enum TrayEvent {
    Registered(Box<StatusNotifierItem>),
    IconChanged(String, Option<TrayIcon>),
    AttentionIconChanged(String, Option<TrayIcon>),
    MenuLayoutChanged(String, Layout),
    StatusChanged(String, String),
    Unregistered(String),
    None,
}

/// SNI `Status` value.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ItemStatus {
    #[default]
    Passive,
    Active,
    NeedsAttention,
}

impl From<&str> for ItemStatus {
    fn from(s: &str) -> Self {
        match s {
            "Active" => Self::Active,
            "NeedsAttention" => Self::NeedsAttention,
            _ => Self::Passive,
        }
    }
}

#[derive(Debug, Clone)]
pub struct StatusNotifierItem {
    pub name: String,
    pub title: String,
    pub icon: Option<TrayIcon>,
    /// `None` while the layout is unknown, or when the item has no menu.
    pub menu: Option<Layout>,
    pub status: ItemStatus,
    pub attention_icon: Option<TrayIcon>,
    item_proxy: StatusNotifierItemProxy<'static>,
    menu_proxy: Option<DBusMenuProxy<'static>>,
}

impl StatusNotifierItem {
    pub async fn new(conn: &zbus::Connection, name: String) -> anyhow::Result<Self> {
        let (dest, path) = dbus::split_service_name(&name);

        // No cache: its `GetAll` would decode every pixmap the item has, and
        // NewIcon, NewAttentionIcon and NewStatus come without a PropertiesChanged.
        let item_proxy = StatusNotifierItemProxy::builder(conn)
            .destination(dest.to_owned())
            .path(path.to_owned())
            .cache_properties(zbus::proxy::CacheProperties::No)
            .build()
            .await?;

        debug!("item_proxy {item_proxy:?}");

        // `Menu` is optional; another error means the object is not there yet.
        let menu_path = match item_proxy.menu().await {
            Ok(path) if !is_no_menu_path(path.as_str()) => Some(path),
            Ok(_) => None,
            Err(err) if is_missing_property(&err) => None,
            Err(err) => return Err(err.into()),
        };

        let icon = current_icon_from_proxy(&item_proxy).await;
        let title = item_proxy.title().await.unwrap_or_default();

        // A failed `Status` read means the client skips the property, not
        // that it is passive; only an explicit `Passive` hides an item.
        let status_str = item_proxy
            .status()
            .await
            .unwrap_or_else(|_| "Active".to_owned());
        let status = ItemStatus::from(status_str.as_str());

        let attention_icon = current_attention_icon_from_proxy(&item_proxy).await;

        let menu_proxy = match menu_path {
            Some(menu_path) => Some(
                dbus::DBusMenuProxy::builder(conn)
                    .destination(dest.to_owned())
                    .path(menu_path.to_owned())
                    .build()
                    .await?,
            ),
            None => {
                debug!("tray item {name} has no menu");
                None
            }
        };

        let menu = match &menu_proxy {
            Some(menu_proxy) => match menu_proxy.get_layout(0, -1, &[]).await {
                Ok((_, layout)) => Some(layout),
                Err(err) => {
                    // A later LayoutUpdated fills it in.
                    debug!("tray item {name}: menu layout unavailable: {err}");
                    None
                }
            },
            None => None,
        };

        Ok(Self {
            name,
            title,
            icon,
            menu,
            status,
            attention_icon,
            item_proxy,
            menu_proxy,
        })
    }

    fn snapshot(&self) -> TrayItem {
        TrayItem {
            name: self.name.clone(),
            title: self.title.clone(),
            icon: self.icon.clone(),
            attention_icon: self.attention_icon.clone(),
            status: self.status,
            menu: self.menu.clone(),
        }
    }

    /// Change notifications for this item. Reads are coalesced, so a signal
    /// burst cannot fill zbus's queue and deadlock the socket reader.
    async fn event_stream(&self, conn: &zbus::Connection) -> BoxStream<'static, TrayEvent> {
        let name = self.name.clone();
        let mut streams: Vec<BoxStream<'static, TrayEvent>> = Vec::with_capacity(4);

        // A signal only triggers a fresh read: its args would decode a
        // pixmap one `Variant` per byte.
        let item_inner = self.item_proxy.inner();
        let properties = zbus::fdo::PropertiesProxy::new(
            conn,
            item_inner.destination().to_owned(),
            item_inner.path().to_owned(),
        )
        .await
        .ok();

        let mut icon_triggers = Vec::with_capacity(4);
        if let Some(properties) = &properties
            && let Ok(properties_changed) = properties.receive_properties_changed().await
        {
            icon_triggers.push(properties_changed.map(|_| ()).boxed());
        }
        if let Ok(new_icon) = self.item_proxy.receive_new_icon().await {
            icon_triggers.push(new_icon.map(|_| ()).boxed());
        }
        if let Ok(new_icon_theme_path) = self.item_proxy.receive_new_icon_theme_path().await {
            icon_triggers.push(new_icon_theme_path.map(|_| ()).boxed());
        }
        // One read once subscribed, so a change that raced `new` is not lost.
        icon_triggers.push(stream::once(std::future::ready(())).boxed());
        let mut last_icon = self.icon.clone();
        streams.push(
            coalesced_reads(select_all(icon_triggers), {
                let item_proxy = self.item_proxy.clone();
                move |()| {
                    let item_proxy = item_proxy.clone();
                    async move { Some(current_icon_from_proxy(&item_proxy).await) }
                }
            })
            .filter_map({
                let name = name.clone();
                move |icon| {
                    let changed = icon != last_icon;
                    if changed {
                        last_icon = icon.clone();
                    }
                    std::future::ready(changed.then(|| TrayEvent::IconChanged(name.clone(), icon)))
                }
            })
            .boxed(),
        );

        let mut attention_triggers = Vec::with_capacity(3);
        if let Some(properties) = &properties
            && let Ok(properties_changed) = properties.receive_properties_changed().await
        {
            attention_triggers.push(properties_changed.map(|_| ()).boxed());
        }
        if let Ok(new_attention_icon) = self.item_proxy.receive_new_attention_icon().await {
            attention_triggers.push(new_attention_icon.map(|_| ()).boxed());
        }
        // One read once subscribed, so a change that raced `new` is not lost.
        attention_triggers.push(stream::once(std::future::ready(())).boxed());
        let mut last_attention = self.attention_icon.clone();
        streams.push(
            coalesced_reads(select_all(attention_triggers), {
                let item_proxy = self.item_proxy.clone();
                move |()| {
                    let item_proxy = item_proxy.clone();
                    async move { Some(current_attention_icon_from_proxy(&item_proxy).await) }
                }
            })
            .filter_map({
                let name = name.clone();
                move |icon| {
                    let changed = icon != last_attention;
                    if changed {
                        last_attention = icon.clone();
                    }
                    std::future::ready(
                        changed.then(|| TrayEvent::AttentionIconChanged(name.clone(), icon)),
                    )
                }
            })
            .boxed(),
        );

        let mut status_triggers = Vec::with_capacity(2);
        if let Ok(new_status) = self.item_proxy.receive_new_status().await {
            status_triggers.push(new_status.map(|_| ()).boxed());
        }
        // One read once subscribed, so a change that raced `new` is not lost.
        status_triggers.push(stream::once(std::future::ready(())).boxed());
        streams.push(coalesced_reads(select_all(status_triggers), {
            let name = name.clone();
            let item_proxy = self.item_proxy.clone();
            move |()| {
                let name = name.clone();
                let item_proxy = item_proxy.clone();
                async move {
                    item_proxy
                        .status()
                        .await
                        .ok()
                        .map(|status| TrayEvent::StatusChanged(name, status))
                }
            }
        }));

        if let Some(menu_proxy) = self.menu_proxy.clone() {
            let mut layout_triggers = Vec::with_capacity(3);
            if let Ok(layout_updated) = menu_proxy.receive_layout_updated().await {
                layout_triggers.push(layout_updated.map(|_| ()).boxed());
            }
            if let Ok(items_removed) = menu_proxy.receive_items_removed().await {
                layout_triggers.push(items_removed.map(|_| ()).boxed());
            }
            // One read once subscribed, so a layout that raced `new` is not
            // lost; a static menu may never emit `LayoutUpdated` again.
            layout_triggers.push(stream::once(std::future::ready(())).boxed());
            streams.push(coalesced_reads(select_all(layout_triggers), {
                let name = name.clone();
                move |()| {
                    debug!("menu layout changed for {name}");

                    let name = name.clone();
                    let menu_proxy = menu_proxy.clone();
                    async move {
                        menu_proxy
                            .get_layout(0, -1, &[])
                            .await
                            .ok()
                            .map(|(_, layout)| TrayEvent::MenuLayoutChanged(name, layout))
                    }
                }
            }));
        }

        select_all(streams).boxed()
    }
}

/// The serializable view of an item that a UI can render.
#[derive(Debug, Clone)]
pub struct TrayItem {
    pub name: String,
    pub title: String,
    pub icon: Option<TrayIcon>,
    pub attention_icon: Option<TrayIcon>,
    pub status: ItemStatus,
    pub menu: Option<Layout>,
}

struct Shared {
    items: Mutex<Vec<StatusNotifierItem>>,
    updates: watch::Sender<Arc<Vec<TrayItem>>>,
}

impl Shared {
    fn publish(&self) {
        let snapshot = {
            let items = self.items.lock().unwrap();
            items.iter().map(StatusNotifierItem::snapshot).collect()
        };
        let _ = self.updates.send(Arc::new(snapshot));
    }

    fn clear(&self) {
        self.items.lock().unwrap().clear();
        self.publish();
    }

    fn apply(&self, event: TrayEvent) {
        let mut items = self.items.lock().unwrap();
        match event {
            TrayEvent::Registered(new_item) => {
                let new_item = *new_item;
                // Replace by name as a defensive fallback, otherwise append.
                match items.iter_mut().find(|item| item.name == new_item.name) {
                    Some(existing_item) => *existing_item = new_item,
                    _ => items.push(new_item),
                }
            }
            TrayEvent::IconChanged(name, icon) => {
                if let Some(item) = items.iter_mut().find(|item| item.name == name) {
                    item.icon = icon;
                }
            }
            TrayEvent::AttentionIconChanged(name, icon) => {
                if let Some(item) = items.iter_mut().find(|item| item.name == name) {
                    item.attention_icon = icon;
                }
            }
            TrayEvent::MenuLayoutChanged(name, layout) => {
                if let Some(item) = items.iter_mut().find(|item| item.name == name) {
                    debug!("menu layout updated, {layout:?}");
                    item.menu = Some(layout);
                }
            }
            TrayEvent::StatusChanged(name, status) => {
                if let Some(item) = items.iter_mut().find(|item| item.name == name) {
                    item.status = ItemStatus::from(status.as_str());
                }
            }
            TrayEvent::Unregistered(name) => {
                items.retain(|item| item.name != name);
            }
            TrayEvent::None => {}
        }
    }
}

/// A handle to the running tray host. Cheap to clone; `updates()` reports the
/// current items after every change.
#[derive(Clone)]
pub struct Tray {
    shared: Arc<Shared>,
    updates: watch::Receiver<Arc<Vec<TrayItem>>>,
}

impl Tray {
    pub fn new() -> Self {
        let (tx, rx) = watch::channel(Arc::new(Vec::new()));
        let shared = Arc::new(Shared {
            items: Mutex::new(Vec::new()),
            updates: tx,
        });
        tokio::spawn(listen(shared.clone()));
        Self {
            shared,
            updates: rx,
        }
    }

    pub fn updates(&self) -> watch::Receiver<Arc<Vec<TrayItem>>> {
        self.updates.clone()
    }

    pub async fn activate(&self, name: &str) -> anyhow::Result<()> {
        let proxy = {
            let items = self.shared.items.lock().unwrap();
            items
                .iter()
                .find(|item| item.name == name)
                .map(|item| item.item_proxy.clone())
        };
        let Some(proxy) = proxy else {
            return Ok(());
        };
        debug!("Activate tray item {name}");
        proxy.activate(0, 0).await?;
        Ok(())
    }

    pub async fn menu_selected(&self, name: &str, id: i32) -> anyhow::Result<()> {
        let proxy = {
            let items = self.shared.items.lock().unwrap();
            items
                .iter()
                .find(|item| item.name == name)
                .and_then(|item| item.menu_proxy.clone())
        };
        let Some(proxy) = proxy else {
            return Ok(());
        };

        debug!("Tray menu click: {name} {id}");
        let layout = menu_clicked(&proxy, id).await?;
        {
            let mut items = self.shared.items.lock().unwrap();
            if let Some(item) = items.iter_mut().find(|item| item.name == name) {
                item.menu = Some(layout);
            }
        }
        self.shared.publish();
        Ok(())
    }
}

impl Default for Tray {
    fn default() -> Self {
        Self::new()
    }
}

async fn menu_clicked(menu_proxy: &DBusMenuProxy<'_>, id: i32) -> anyhow::Result<Layout> {
    let value = zbus::Variant::I32(32).try_to_owned()?;
    let timestamp = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|duration| duration.subsec_micros())
        .unwrap_or_default();
    menu_proxy.event(id, "clicked", &value, timestamp).await?;

    let (_, layout) = menu_proxy.get_layout(0, -1, &[]).await?;

    Ok(layout)
}

enum State {
    Init,
    Active {
        conn: zbus::Connection,
        /// Our `org.freedesktop.StatusNotifierHost-<pid>-<n>` name, if we got it.
        host: Option<String>,
        /// Kept across event-stream rebuilds so no change is missed.
        watcher_owner: BoxStream<'static, Option<UniqueName<'static>>>,
        /// Re-register the host and send a fresh `Init`.
        reload: bool,
    },
    Error,
}

static HOST_ID: AtomicU32 = AtomicU32::new(0);

/// Uncached: a foreign watcher need not emit `PropertiesChanged`.
async fn watcher_proxy(
    conn: &zbus::Connection,
) -> zbus::Result<StatusNotifierWatcherProxy<'static>> {
    StatusNotifierWatcherProxy::builder(conn)
        .cache_properties(zbus::proxy::CacheProperties::No)
        .build()
        .await
}

type LoadedItem = (StatusNotifierItem, BoxStream<'static, TrayEvent>);
type ItemLoad = BoxFuture<'static, (String, usize, Result<anyhow::Result<LoadedItem>, Aborted>)>;

/// Per-item loads and streams by name. Loads run as futures, so awaiting one
/// cannot stop polling the streams.
#[derive(Default)]
struct ItemStreams {
    events: SelectAll<BoxStream<'static, TrayEvent>>,
    handles: HashMap<String, AbortHandle>,
    /// In flight or waiting for a retry.
    loads: FuturesUnordered<ItemLoad>,
    load_handles: HashMap<String, AbortHandle>,
}

impl ItemStreams {
    /// Loads `name` after `delay`, unless it is loaded or loading.
    fn load(&mut self, conn: &zbus::Connection, name: String, attempt: usize, delay: Duration) {
        if self.handles.contains_key(&name) || self.load_handles.contains_key(&name) {
            return;
        }

        let conn = conn.clone();
        let (load, handle) = future::abortable({
            let name = name.clone();
            async move {
                tokio::time::sleep(delay).await;
                let item = StatusNotifierItem::new(&conn, name).await?;
                let events = item.event_stream(&conn).await;
                anyhow::Ok((item, events))
            }
        });
        self.load_handles.insert(name.clone(), handle);
        self.loads
            .push(load.map(move |result| (name, attempt, result)).boxed());
    }

    /// Hands a finished load's subscriptions over, or queues a retry.
    fn finish_load(
        &mut self,
        conn: &zbus::Connection,
        name: String,
        attempt: usize,
        result: anyhow::Result<LoadedItem>,
    ) -> Option<StatusNotifierItem> {
        self.load_handles.remove(&name);
        match result {
            Ok((item, events)) => {
                let (events, handle) = abortable(events);
                self.events.push(events.boxed());
                self.handles.insert(name, handle);
                Some(item)
            }
            Err(err) => {
                match retry_delay(attempt) {
                    Some(delay) => {
                        debug!("tray item {name} not ready (attempt {attempt}): {err}");
                        self.load(conn, name, attempt + 1, delay);
                    }
                    None => warn!("Giving up on tray item {name}: {err}"),
                }
                None
            }
        }
    }

    fn remove(&mut self, name: &str) {
        for handles in [&mut self.handles, &mut self.load_handles] {
            if let Some(handle) = handles.remove(name) {
                handle.abort();
            }
        }
    }
}

impl Tray {
    async fn request_host_name(conn: &zbus::Connection) -> Option<String> {
        let host = format!(
            "org.freedesktop.StatusNotifierHost-{}-{}",
            std::process::id(),
            HOST_ID.fetch_add(1, Ordering::Relaxed) + 1
        );
        match conn
            .request_name_with_flags(host.as_str(), RequestNameFlags::DO_NOT_QUEUE)
            .await
        {
            Ok(RequestNameReply::PrimaryOwner | RequestNameReply::AlreadyOwner) => Some(host),
            Ok(reply) => {
                warn!("Failed to own {host}: {reply:?}");
                None
            }
            Err(err) => {
                warn!("Failed to own {host}: {err}");
                None
            }
        }
    }

    /// Watcher-driven events. Per-item loads run alongside the streams, so a
    /// registration never rebuilds them.
    async fn events(
        conn: &zbus::Connection,
    ) -> anyhow::Result<impl Stream<Item = TrayEvent> + use<>> {
        let watcher = watcher_proxy(conn).await?;

        // Subscribe before reading the list, so an item registering in between
        // is seen by one of the two.
        let mut registered = watcher.receive_status_notifier_item_registered().await?;
        let mut unregistered = watcher.receive_status_notifier_item_unregistered().await?;
        let items = watcher.registered_status_notifier_items().await?;

        let conn = conn.clone();
        let (tx, rx) = tokio::sync::mpsc::unbounded_channel();
        tokio::spawn(async move {
            let mut streams = ItemStreams::default();

            // `Init` is empty: these loads are the single source of tray
            // items, and their `Registered` events populate the tray.
            for name in items {
                streams.load(&conn, name, 0, Duration::ZERO);
            }

            loop {
                // No arm awaits: every stream has to keep being polled.
                let event = tokio::select! {
                    _ = tx.closed() => break,
                    Some(signal) = registered.next() => {
                        if let Ok(args) = signal.args() {
                            let name = args.service.to_string();
                            debug!("registered {name}");

                            streams.load(&conn, name, 0, Duration::ZERO);
                        }
                        None
                    }
                    Some((name, attempt, result)) = streams.loads.next() => match result {
                        Ok(result) => streams
                            .finish_load(&conn, name, attempt, result)
                            .map(|item| TrayEvent::Registered(Box::new(item))),
                        // Cancelled by `Unregistered`.
                        Err(Aborted) => None,
                    },
                    Some(signal) = unregistered.next() => {
                        match signal.args() {
                            Ok(args) => {
                                let name = args.service.to_string();
                                debug!("unregistered {name}");

                                streams.remove(&name);
                                Some(TrayEvent::Unregistered(name))
                            }
                            _ => None,
                        }
                    }
                    Some(event) = streams.events.next() => Some(event),
                    else => break,
                };

                if let Some(event) = event
                    && tx.send(event).is_err()
                {
                    break;
                }
            }
        });

        let mut rx = rx;
        Ok(futures::stream::poll_fn(move |cx| rx.poll_recv(cx)))
    }

    async fn start_listening(shared: &Shared, state: State, failing: &mut bool) -> State {
        match state {
            State::Init => match StatusNotifierWatcher::start_server().await {
                Ok(conn) => {
                    let watcher_owner = match watcher_proxy(&conn).await {
                        Ok(watcher) => watcher.inner().receive_owner_changed().await,
                        Err(err) => Err(err),
                    };
                    match watcher_owner {
                        Ok(watcher_owner) => State::Active {
                            host: Tray::request_host_name(&conn).await,
                            conn,
                            watcher_owner: watcher_owner.boxed(),
                            reload: true,
                        },
                        Err(err) => {
                            failed(
                                failing,
                                format_args!("Failed to watch the tray watcher: {err}"),
                            );

                            State::Error
                        }
                    }
                }
                Err(err) => {
                    failed(
                        failing,
                        format_args!("Failed to connect to system bus: {err}"),
                    );

                    State::Error
                }
            },
            State::Active {
                conn,
                host,
                mut watcher_owner,
                reload,
            } => {
                info!("Listening for tray events");

                if reload
                    && let Some(host) = &host
                    && let Err(err) = async {
                        watcher_proxy(&conn)
                            .await?
                            .register_status_notifier_host(host)
                            .await
                    }
                    .await
                {
                    debug!("Failed to register tray host {host}: {err}");
                }

                // Subscribe before reading the items, so none is missed.
                let events = Self::events(&conn).await;
                let mut events = match events {
                    Ok(events) => {
                        *failing = false;

                        if reload {
                            info!("Tray service initialized");
                            shared.clear();
                        }
                        events
                    }
                    Err(err) => {
                        if reload {
                            shared.clear();
                        }

                        // No watcher on the bus: nothing changes until one
                        // appears, so wait for the owner change instead of
                        // polling and re-registering every few seconds.
                        if is_no_watcher(&err) {
                            *failing = false;
                            debug!("No tray watcher on the bus, waiting for one: {err}");

                            return match watcher_owner.next().await {
                                Some(_) => State::Active {
                                    conn,
                                    host,
                                    watcher_owner,
                                    reload: true,
                                },
                                None => State::Error,
                            };
                        }

                        failed(
                            failing,
                            format_args!("Failed to listen for tray events: {err}"),
                        );

                        // Retry on the same connection, but wake up early if
                        // the watcher owner changes.
                        let retry = tokio::select! {
                            _ = tokio::time::sleep(RETRY_DELAY) => true,
                            owner = watcher_owner.next() => owner.is_some(),
                        };
                        return if retry {
                            State::Active {
                                conn,
                                host,
                                watcher_owner,
                                reload: true,
                            }
                        } else {
                            State::Error
                        };
                    }
                };

                loop {
                    let next = match select(events.next(), watcher_owner.next()).await {
                        Either::Left((event, _)) => Either::Left(event),
                        Either::Right((owner, _)) => Either::Right(owner),
                    };
                    match next {
                        Either::Left(Some(event)) => {
                            debug!("tray data {event:?}");

                            // No rebuild on registration: the event stream
                            // adds and drops per-item streams itself.
                            shared.apply(event);
                            shared.publish();
                        }
                        Either::Left(None) => {
                            break State::Active {
                                conn,
                                host,
                                watcher_owner,
                                reload: false,
                            };
                        }
                        Either::Right(Some(owner)) => {
                            info!("Tray watcher owner changed to {owner:?}, reloading items");
                            break State::Active {
                                conn,
                                host,
                                watcher_owner,
                                reload: true,
                            };
                        }
                        Either::Right(None) => {
                            failed(failing, format_args!("Tray watcher owner stream ended"));
                            break State::Error;
                        }
                    }
                }
            }
            State::Error => {
                debug!("Tray service error, retrying in {RETRY_DELAY:?}");

                tokio::time::sleep(RETRY_DELAY).await;
                State::Init
            }
        }
    }
}

async fn listen(shared: Arc<Shared>) {
    let mut state = State::Init;
    let mut failing = false;

    loop {
        state = Tray::start_listening(&shared, state, &mut failing).await;
    }
}

#[cfg(test)]
mod tests {
    use super::{
        ItemStatus, TrayIcon, is_missing_property, is_no_menu_path, is_no_watcher, pixmap_to_icon,
        retry_delay,
    };
    use crate::tray::dbus::Icon;
    use std::time::Duration;

    fn valid_pixmap(width: i32, height: i32) -> Icon {
        Icon {
            width,
            height,
            bytes: vec![0u8; (width as usize) * (height as usize) * 4],
        }
    }

    #[test]
    fn item_status_parses_active() {
        assert_eq!(ItemStatus::from("Active"), ItemStatus::Active);
    }

    #[test]
    fn item_status_parses_needs_attention() {
        assert_eq!(
            ItemStatus::from("NeedsAttention"),
            ItemStatus::NeedsAttention
        );
    }

    #[test]
    fn item_status_defaults_passive_for_unknown_and_empty() {
        assert_eq!(ItemStatus::from("Passive"), ItemStatus::Passive);
        assert_eq!(ItemStatus::from(""), ItemStatus::Passive);
        assert_eq!(ItemStatus::from("garbage"), ItemStatus::Passive);
    }

    #[test]
    fn item_status_default_is_passive() {
        assert_eq!(ItemStatus::default(), ItemStatus::Passive);
    }

    #[test]
    fn pixmap_to_icon_accepts_valid_pixmap() {
        let icon = valid_pixmap(24, 24);
        let result = pixmap_to_icon(vec![icon]);
        assert!(result.is_some());
    }

    #[test]
    fn pixmap_to_icon_rejects_zero_dimension_pixmap() {
        let icon = Icon {
            width: 0,
            height: 24,
            bytes: vec![],
        };
        assert!(pixmap_to_icon(vec![icon]).is_none());
    }

    #[test]
    fn pixmap_to_icon_rejects_byte_mismatch() {
        let icon = Icon {
            width: 24,
            height: 24,
            bytes: vec![0u8; 100],
        };
        assert!(pixmap_to_icon(vec![icon]).is_none());
    }

    #[test]
    fn pixmap_to_icon_picks_largest_pixmap() {
        let small = valid_pixmap(16, 16);
        let large = valid_pixmap(48, 48);

        let result = pixmap_to_icon(vec![small, large]).expect("expected an icon");

        assert!(matches!(
            result,
            TrayIcon::Pixmap {
                width: 48,
                height: 48,
                ..
            }
        ));
    }

    #[test]
    fn pixmap_to_icon_converts_argb_to_rgba() {
        let mut icon = valid_pixmap(1, 1);
        icon.bytes = vec![0x11, 0x22, 0x33, 0x44];

        let TrayIcon::Pixmap { rgba, .. } = pixmap_to_icon(vec![icon]).unwrap() else {
            panic!("expected a pixmap");
        };
        assert_eq!(rgba.as_ref(), [0x22, 0x33, 0x44, 0x11]);
    }

    #[test]
    fn pixmap_to_icon_returns_none_for_empty_vec() {
        assert!(pixmap_to_icon(Vec::new()).is_none());
    }

    #[test]
    fn no_menu_paths_are_recognized() {
        assert!(is_no_menu_path(""));
        assert!(is_no_menu_path("/"));
        assert!(is_no_menu_path("/NO_DBUSMENU"));
        assert!(!is_no_menu_path("/MenuBar"));
        assert!(!is_no_menu_path("/com/example/Menu"));
    }

    #[test]
    fn missing_property_errors_are_not_load_failures() {
        for err in [
            zbus::fdo::Error::UnknownProperty("Menu".into()),
            zbus::fdo::Error::InvalidArgs("Menu".into()),
        ] {
            assert!(is_missing_property(&zbus::Error::FDO(Box::new(err))));
        }

        assert!(!is_missing_property(&zbus::Error::FDO(Box::new(
            zbus::fdo::Error::ServiceUnknown("org.example.StatusNotifierItem".into())
        ))));
        assert!(!is_missing_property(&zbus::Error::Failure(
            "connection closed".into()
        )));
    }

    #[test]
    fn retries_stop_after_the_configured_delays() {
        assert_eq!(retry_delay(0), Some(Duration::from_millis(500)));
        assert_eq!(retry_delay(1), Some(Duration::from_secs(2)));
        assert_eq!(retry_delay(2), Some(Duration::from_secs(5)));
        assert_eq!(retry_delay(3), None);
        assert_eq!(retry_delay(usize::MAX), None);
    }

    #[test]
    fn missing_watcher_errors_are_recognized() {
        for err in [
            zbus::fdo::Error::ServiceUnknown("org.kde.StatusNotifierWatcher".into()),
            zbus::fdo::Error::NameHasNoOwner("org.kde.StatusNotifierWatcher".into()),
        ] {
            let err = anyhow::Error::new(zbus::Error::FDO(Box::new(err)));
            assert!(is_no_watcher(&err));
        }

        let err = anyhow::Error::new(zbus::Error::Failure("connection closed".into()));
        assert!(!is_no_watcher(&err));
    }
}
