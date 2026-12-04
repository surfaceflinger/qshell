# qshell parity TODO

Only missing work is listed. Appearance colors and fonts are intentionally left
to the Qt platform theme for the personal config; they are listed only under
complete parity, where ashell exposes them.

## Missing from the personal config

### Bar modules

- [ ] MediaPlayer cava visualizer (`menu_visualizer = true`).
- [ ] Notification grouping (`grouped = true`); toasts and history currently keep one card per notification id.

### Settings popup

- [x] More buttons for Wi-Fi (`wifi_more_cmd`), VPN (`vpn_more_cmd`), Bluetooth (`bluetooth_more_cmd`) and output (`audio_sinks_more_cmd`); input is intentionally omitted.
- [x] DND toggle in the notification menu (moved from the settings toggles row).
- [x] Esc closes the popup (`enable_esc_key = true`).

### Workspaces

- [ ] `indicator_format = "NameAndIcons"`: show workspace name plus window icons; the niri backend currently sends only id/name/active/urgent.

### Tempo

- [ ] Calendar popup when the clock is clicked.

Weather is not required for this config (`weather_indicator = "None"`). Added by user: THIS IS FALSE. Weather indicator means that there's a symbol for weather on bar on some side of clock. Weather inside of Tempo is a separate thing.

### Indicators and OSD

- [ ] Battery bar format: default is `IconAndPercentage`, qshell only shows the icon.
- [ ] Airplane and idle-inhibitor OSD feedback.

### Behavior

- [ ] Animations (`animations.enabled = true`). Ensure QT native.
- [ ] Config hot reload; the config is currently read once at startup.

### Deployment

- [x] Launcher/Nix wrapper that provides Oxygen, QtSVG, LayerShellQt and optionally ddcutil.
- [ ] Switch `programs.ashell.package` to qshell. The existing niri autostart keeps working because the package installs `bin/ashell`.

## Missing for complete ashell parity

Everything above, plus the modules and options not used by this config.

### Modules not used by this config

- [ ] Keyboard layout.
- [ ] Keyboard locks.
- [ ] Keyboard submap.
- [ ] Window title.
- [ ] System info.
- [ ] Updates.
- [ ] Minimap.
- [ ] Custom modules.
- [ ] Weather in Tempo (current conditions, forecast, indicator).

### Settings depth

- [ ] Audio output/input device and port pickers.
- [ ] Keyboard backlight control.
- [ ] Hibernate and any remaining power-menu commands (`hibernate_cmd`).
- [ ] Battery options: `battery_format`, `battery_hide_when_full`, `battery_health`.
- [ ] Peripheral options: `peripheral_indicators`, `peripheral_battery_format`, `peripheral_expanded_by_default`.
- [ ] Notification options: `toast_duration`, `toast_width`, `remove_dnd_btn`; DND state is session-only.
- [ ] Network backend selection (NetworkManager/iwd).

### Tray

Only StatusNotifierItem appindicators are supported; legacy XEmbed icons are
intentionally not shown.

- [ ] Tray options: `blocklist` and `right_click`; the tray currently shows every active item and left click opens its menu.

### Config and appearance

- [ ] Full `modules` layout parsing, including grouped right-side modules.
- [ ] Full indicator list and per-indicator format options.
- [ ] `position`, `layer`, margins/radius and menu opacity.
- [ ] OSD options (`enabled`, volume/brightness percentages).
- [ ] Remaining appearance options that do not conflict with the Qt theme: colors, opacity, workspace colors, bar surface.
- [ ] Per-module font sizes, where compatible with the platform theme.
- [ ] Animations configuration.
- [ ] Config hot reload.

### Infrastructure

- [ ] Full IPC command and event set (brightness, power profile, media, notifications, etc.).
- [ ] Translations/i18n.
- [ ] Full tray/notification/media D-Bus coverage, including edge cases.
- [ ] Multi-monitor behavior beyond bars: OSD target screen, workspace filtering, per-output state.
