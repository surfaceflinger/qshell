# Configuration

qshell reads the same file as ashell:

```
$XDG_CONFIG_HOME/ashell/config.toml
```

The file is read once at startup. Hot reload is not implemented yet.

## Supported keys

| Key | Meaning |
| --- | --- |
| `position` | `"Bottom"` moves the bar to the bottom edge. |
| `appearance.success_color` | Success/warning tint for indicators. |
| `appearance.warning_color` | Privacy warning tint. |
| `settings.lock_cmd` | Power menu lock command. |
| `settings.suspend_cmd` | Power menu suspend command. |
| `settings.logout_cmd` | Power menu logout command. |
| `settings.reboot_cmd` | Power menu reboot command. |
| `settings.shutdown_cmd` | Power menu shutdown command. |
| `settings.max_volume` | Maximum audio percentage, default 100. |
| `settings.volume_step` | Volume scroll step, default 5. |
| `settings.wifi_more_cmd` | Command for the Wi-Fi "More" button. |
| `settings.vpn_more_cmd` | Command for the VPN "More" button. |
| `settings.bluetooth_more_cmd` | Command for the Bluetooth "More" button. |
| `settings.audio_sinks_more_cmd` | Command for the output "More" button. |

## Not applied yet

The Qt app currently hardcodes the personal module layout and indicator list.
These are not read from config yet:

- `modules`
- `settings.indicators`
- `settings.battery_format`, `peripheral_battery_format`, indicator formats
- `settings.peripheral_indicators`
- `settings.battery_hide_when_full`, `battery_health`
- `media_player.*`
- `tray.*`
- `notifications.*`
- `workspaces.*`
- `tempo.*`
- `osd.*`
- `animations.*`
- appearance colors and per-module font sizes beyond success/warning

The full list is in [`qt/TODO.md`](../../qt/TODO.md).
