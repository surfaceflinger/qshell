# ashell-qt smoke test

Run the app with the theme and SVG plugin paths (the launcher will do this once packaged):

```sh
XDG_DATA_DIRS=/nix/store/52kijbmh3yjn9chmn0yl26mdb9li4qdc-oxygen-icons-6.32.0/share:/nix/store/2zgca187kzj7nayadg54ad1ay6pb1f22-adwaita-icon-theme-51.0/share:$XDG_DATA_DIRS \
QT_QPA_PLATFORM=wayland \
QT_PLUGIN_PATH=/nix/store/3lzhvkby4qijfb79sr1506gndrzf3xni-qtsvg-6.12.0/lib/qt-6/plugins:/nix/store/0xijbr6p1cdmzg7qhaf1gmyffjcjarhs-qtbase-6.12.0/lib/qt-6/plugins:/nix/store/aiv8r1dcy5ma7vg79wgg5iq67dmdbyvk-layer-shell-qt-6.8.3/lib/qt-6/plugins \
./target/debug/ashell-qt
```

Log: `/tmp/opencode/ashell-qt.log`.

## 1. Bar

1. The bar spans the top edge and reserves its height.
2. Workspaces 1..N on the left; the active one is visibly checked.
3. Click each workspace: it activates.
4. Hover the numbers and scroll up/down: previous/next workspace, clamped at the ends.
5. Clock in the center: `Thu 2026/12/03 15:00`.
6. Right side, in order: idle indicator (only when on), power profile, output, microphone (only when muted), Bluetooth, network, VPN (only when connected), menu icon.
7. Hover any right-side icon: the whole group gets one highlight, no separate border on the hovered icon.
8. Click any of them: the quick settings popup opens under the group, right aligned.

## 2. Quick settings

1. Click outside: the popup closes.
2. Wi-Fi, Bluetooth, airplane and idle icons render and toggle.
3. Power profile combo follows `powerprofilesctl get` and changes it.
4. Audio rows: mute, slider and percentage on one line, output and microphone separately.
5. Dragging the audio slider changes the volume; the OSD does not appear while the popup is open.
6. Close the popup and change volume with the keyboard: bottom-center OSD, 48px from the bottom, with a progress bar; mute shows `Muted`.
7. Idle indicator in the bar appears only while the inhibitor is on; `systemd-inhibit --list` is not the right check (Wayland idle-inhibit).
8. VPN group appears only when NetworkManager has VPN profiles; checkbox toggles the VPN.

## 3. Wi-Fi

1. Rows show `<signal icon> SSID (strength%)`, current pinned first and bold, then best signal down.
2. Exactly one checkbox is checked; checking another reconnects to it.
3. Right-click a row: `Connect` or `Disconnect` (whichever applies), plus `Forget` for saved profiles.
4. Click an unsaved secured network: the password group appears inline in the popup; typing must reach the field.
5. Enter the password and press Connect: the new network connects and the old one disconnects.
6. Wrong password: NetworkManager asks again through the secret agent; the inline password group reappears.
7. Cancel: no connection change.
8. `Forget` deletes the saved profile (be ready to re-enter its password).

## 4. Bluetooth

1. Rows show `name (battery%)` when BlueZ reports a battery; no icons in the list.
2. Connected devices first and bold, then by battery, then name.
3. Checkboxes are independent: several devices can be connected.
4. Right-click: `Connect`/`Disconnect`, `Forget` for paired devices.
5. `Forget` unpairs the device.

## 5. IPC and hotkeys

1. `ashell msg volume-up`, `volume-down`, `volume-toggle-mute`: volume changes and the OSD appears.
2. `ashell msg microphone-toggle-mute`: microphone OSD, mic indicator appears in the bar.
3. The old installed client is compatible; the socket is `$XDG_RUNTIME_DIR/ashell.sock`.

## 6. Logs

```sh
tail -f /tmp/opencode/ashell-qt.log
```

Expected startup lines: `ipc listening`, `NetworkManager network events`, `PulseAudio server`, `NetworkManager secret agent`.

## Not ported yet

- Power header (battery, lock/suspend/logout/reboot/shutdown).
- Config file parsing (layout, commands, volume max, position).
- Brightness and battery UI (no hardware on this machine).
- Brightness OSD and IPC, airplane/idle IPC commands.
- Translations and animations.
