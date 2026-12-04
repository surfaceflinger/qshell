//! Airplane mode as a radio policy over rfkill: every Wi-Fi and Bluetooth
//! radio blocked. gsd-rfkill does the same over every radio type.
//!
//! It works without a network daemon, and both network daemons use the same
//! switches: NetworkManager reports `WirelessEnabled` false while the wlan
//! switches are soft-blocked and unblocks them when it is set back to true,
//! and an iwd adapter's `Powered` is its wlan switch's soft block. Wi-Fi turned
//! off in NetworkManager before airplane mode stays off after it.

use crate::{
    rfkill::{self, Control, Kind, Switch, Switches},
    stream::{channel, send},
};
use anyhow::Context;
use futures::{Stream, StreamExt};
use log::{debug, info, warn};
use std::{
    env, fs,
    path::PathBuf,
    pin::pin,
    sync::{Arc, Mutex},
};

const RADIOS: [Kind; 2] = [Kind::Wlan, Kind::Bluetooth];

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub enum AirplaneMode {
    /// No Wi-Fi or Bluetooth rfkill switch, or no rfkill at all.
    #[default]
    Unavailable,
    /// At least one Wi-Fi or Bluetooth radio is unblocked.
    Off,
    /// Every Wi-Fi and Bluetooth radio is blocked, in software or by a
    /// hardware switch.
    On,
}

impl AirplaneMode {
    pub fn from_switches(switches: &Switches) -> Self {
        let mut radios = radios(switches).peekable();
        if radios.peek().is_none() {
            Self::Unavailable
        } else if radios.all(Switch::blocked) {
            Self::On
        } else {
            Self::Off
        }
    }

    /// Whether `command` turns airplane mode on, `None` when it is unavailable.
    fn target(self, command: AirplaneCommand) -> Option<bool> {
        match (self, command) {
            (Self::Unavailable, _) => None,
            (_, AirplaneCommand::Set(enable)) => Some(enable),
            (Self::Off, AirplaneCommand::Toggle) => Some(true),
            (Self::On, AirplaneCommand::Toggle) => Some(false),
        }
    }
}

fn radios(switches: &Switches) -> impl Iterator<Item = &Switch> {
    switches
        .values()
        .filter(|switch| RADIOS.contains(&switch.kind))
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct AirplaneData {
    pub mode: AirplaneMode,
    /// Whether this process may change the rfkill switches. Without it,
    /// airplane mode can only be followed.
    pub writable: bool,
    /// Every Wi-Fi and Bluetooth radio is blocked by a hardware switch, which
    /// keeps airplane mode on.
    pub hardware_blocked: bool,
}

impl AirplaneData {
    fn new(switches: &Switches, writable: bool) -> Self {
        let mode = AirplaneMode::from_switches(switches);
        if mode == AirplaneMode::Unavailable {
            return Self::default();
        }

        Self {
            mode,
            writable,
            hardware_blocked: radios(switches).all(|switch| switch.hard),
        }
    }

    pub fn is_on(&self) -> bool {
        self.mode == AirplaneMode::On
    }

    /// Whether airplane mode can be turned on or off from here.
    pub fn can_change(&self) -> bool {
        self.writable && self.mode != AirplaneMode::Unavailable
    }

    /// Whether `command` turns airplane mode on, `None` when it can't change
    /// anything. Sending the result as [`AirplaneCommand::Set`] acts on this
    /// state, not on whatever it is by the time the command runs.
    pub fn target(&self, command: AirplaneCommand) -> Option<bool> {
        self.can_change()
            .then(|| self.mode.target(command))
            .flatten()
    }

    /// Whether airplane mode is on after `command`, `None` when it can't
    /// change anything. A hardware block keeps it on.
    pub fn after(&self, command: AirplaneCommand) -> Option<bool> {
        self.target(command)
            .map(|enable| enable || self.hardware_blocked)
    }
}

/// Turning airplane mode on soft-blocks every Wi-Fi and Bluetooth switch,
/// off soft-unblocks them all. A hardware block can't be lifted from here,
/// so it keeps airplane mode on.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AirplaneCommand {
    Toggle,
    Set(bool),
}

#[derive(Debug, Clone)]
pub struct Airplane {
    /// Per radio (Wi-Fi, Bluetooth), whether it was unblocked before airplane
    /// mode blocked it. `None` while airplane mode is off.
    previous: Arc<Mutex<Option<(bool, bool)>>>,
}

impl Airplane {
    pub async fn connect() -> anyhow::Result<Self> {
        Ok(Self {
            previous: Arc::new(Mutex::new(None)),
        })
    }

    /// Yields the current state first, then a snapshot whenever it changes.
    pub fn updates(&self) -> impl Stream<Item = AirplaneData> + Send + 'static {
        channel(16, |mut output| async move {
            let mut last = None;
            let mut warned = false;
            let mut switches = pin!(rfkill::switches());

            while let Some(state) = switches.next().await {
                let data = state.map_or_else(AirplaneData::default, |state| {
                    AirplaneData::new(&state.switches, state.writable)
                });
                if data.mode != AirplaneMode::Unavailable
                    && !data.writable
                    && !std::mem::replace(&mut warned, true)
                {
                    info!(
                        "No write access to /dev/rfkill, the rfkill switches can't be changed: it needs an active systemd-logind seat or the rfkill group"
                    );
                }
                if !send(&mut output, &mut last, data).await {
                    return;
                }
            }
        })
    }

    pub async fn execute(&self, command: AirplaneCommand) -> anyhow::Result<()> {
        let control = Control::open().context("open /dev/rfkill for writing")?;
        let enable = AirplaneMode::from_switches(control.switches())
            .target(command)
            .context("No Wi-Fi or Bluetooth radio to block")?;
        debug!("Setting airplane mode to {enable}");

        if enable {
            // BlueZ leaves the rfkill switch unblocked when the adapter is
            // powered off, so the switch alone can't tell whether Bluetooth
            // was on. Query before taking the lock: no await while it is held.
            let bluetooth = bluetooth_powered().await;
            let mut previous = self.previous.lock().unwrap();
            if previous.is_none() {
                let unblocked = |kind| {
                    control
                        .switches()
                        .values()
                        .any(|switch| switch.kind == kind && !switch.blocked())
                };
                let bluetooth = bluetooth.unwrap_or_else(|| unblocked(Kind::Bluetooth));
                let state = (unblocked(Kind::Wlan), bluetooth);
                *previous = Some(state);
                save_previous(state);
            }
            control
                .set_soft_blocks(&RADIOS, true)
                .context("write /dev/rfkill")
        } else {
            // No record in memory can happen after a restart: the state file
            // keeps what was on before airplane mode blocked it.
            let previous = self
                .previous
                .lock()
                .unwrap()
                .take()
                .or_else(load_previous)
                .unwrap_or((true, true));
            clear_previous();
            for (kind, was_unblocked) in [(Kind::Wlan, previous.0), (Kind::Bluetooth, previous.1)] {
                control.set_soft_blocks(&[kind], !was_unblocked)?;
            }
            Ok(())
        }
    }
}

/// BlueZ's powered state for the first adapter, `None` when BlueZ isn't running.
async fn bluetooth_powered() -> Option<bool> {
    use std::collections::HashMap;
    use zbus::OwnedVariant;

    let conn = zbus::Connection::system().await.ok()?;
    let reply = conn
        .call_method(
            Some("org.bluez"),
            "/",
            Some("org.freedesktop.DBus.ObjectManager"),
            "GetManagedObjects",
            &(),
        )
        .await
        .ok()?;
    let objects: HashMap<zbus::OwnedObjectPath, HashMap<String, HashMap<String, OwnedVariant>>> =
        reply.body().deserialize().ok()?;

    objects.values().find_map(|interfaces| {
        interfaces
            .get("org.bluez.Adapter1")?
            .get("Powered")?
            .downcast_ref::<bool>()
            .ok()
    })
}

/// `$XDG_STATE_HOME/ashell/airplane-mode`, else `~/.local/state/...`.
fn state_path() -> Option<PathBuf> {
    let base = env::var_os("XDG_STATE_HOME")
        .map(PathBuf::from)
        .or_else(|| env::var_os("HOME").map(|home| PathBuf::from(home).join(".local/state")))?;
    Some(base.join("ashell/airplane-mode"))
}

fn load_previous() -> Option<(bool, bool)> {
    let text = fs::read_to_string(state_path()?).ok()?;
    let mut parts = text.split_whitespace();
    let wlan = parts.next()?.parse().ok()?;
    let bluetooth = parts.next()?.parse().ok()?;
    Some((wlan, bluetooth))
}

fn save_previous(state: (bool, bool)) {
    let Some(path) = state_path() else {
        return;
    };
    if let Some(dir) = path.parent()
        && let Err(err) = fs::create_dir_all(dir)
    {
        warn!("airplane mode: create {}: {err}", dir.display());
        return;
    }
    if let Err(err) = fs::write(
        &path,
        format!("{} {}\n", u8::from(state.0), u8::from(state.1)),
    ) {
        warn!("airplane mode: write {}: {err}", path.display());
    }
}

fn clear_previous() {
    let Some(path) = state_path() else {
        return;
    };
    if let Err(err) = fs::remove_file(&path)
        && err.kind() != std::io::ErrorKind::NotFound
    {
        warn!("airplane mode: remove {}: {err}", path.display());
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn wwan() -> Kind {
        Kind::from_raw(5)
    }

    fn switches(radios: &[(Kind, bool, bool)]) -> Switches {
        radios
            .iter()
            .zip(0..)
            .map(|(&(kind, soft, hard), idx)| (idx, Switch { kind, soft, hard }))
            .collect()
    }

    fn mode(radios: &[(Kind, bool, bool)]) -> AirplaneMode {
        AirplaneMode::from_switches(&switches(radios))
    }

    #[test]
    fn unavailable_without_radio_switches() {
        assert_eq!(mode(&[]), AirplaneMode::Unavailable);
        assert_eq!(mode(&[(wwan(), true, false)]), AirplaneMode::Unavailable);
    }

    #[test]
    fn on_when_every_radio_is_blocked() {
        assert_eq!(
            mode(&[(Kind::Bluetooth, true, false), (Kind::Wlan, true, false)]),
            AirplaneMode::On
        );
    }

    #[test]
    fn off_when_any_radio_is_unblocked() {
        assert_eq!(
            mode(&[(Kind::Bluetooth, false, false), (Kind::Wlan, true, false)]),
            AirplaneMode::Off
        );
    }

    #[test]
    fn hard_block_counts_as_blocked() {
        assert_eq!(
            mode(&[(Kind::Bluetooth, true, false), (Kind::Wlan, false, true)]),
            AirplaneMode::On
        );
    }

    #[test]
    fn other_radio_types_are_ignored() {
        assert_eq!(
            mode(&[(Kind::Wlan, true, false), (wwan(), false, false)]),
            AirplaneMode::On
        );
    }

    #[test]
    fn toggle_turns_off_unless_hardware_blocked() {
        let soft = AirplaneData::new(
            &switches(&[(Kind::Wlan, true, false), (Kind::Bluetooth, true, true)]),
            true,
        );
        assert_eq!(soft.target(AirplaneCommand::Toggle), Some(false));
        assert_eq!(soft.after(AirplaneCommand::Toggle), Some(false));

        let hard = AirplaneData::new(
            &switches(&[(Kind::Wlan, false, true), (Kind::Bluetooth, true, true)]),
            true,
        );
        assert!(hard.hardware_blocked);
        assert_eq!(hard.target(AirplaneCommand::Toggle), Some(false));
        assert_eq!(hard.after(AirplaneCommand::Toggle), Some(true));
        assert_eq!(hard.after(AirplaneCommand::Set(false)), Some(true));
    }

    #[test]
    fn no_change_without_write_access_or_radios() {
        let read_only = AirplaneData::new(&switches(&[(Kind::Wlan, false, false)]), false);
        assert!(!read_only.can_change());
        assert_eq!(read_only.target(AirplaneCommand::Toggle), None);
        assert!(!AirplaneData::default().can_change());
        assert_eq!(
            AirplaneData::default().after(AirplaneCommand::Set(true)),
            None
        );
    }
}
