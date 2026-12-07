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
| `media_player.menu_visualizer` | Render a `cava` audio visualizer behind the media popup when playing. |
| `media_player.visualizer_framerate` | CAVA framerate (1 to 144, default 30). |
| `notifications.grouped` | Group notifications by app name in the notifications menu. |
| `tempo.weather_location` | Location for Open-Meteo weather (`"Current"`, `{ City = "..." }`, or `{ Coordinates = [lat, lon] }`). |
| `tempo.weather_indicator` | Bar weather display (`"None"`, `"Icon"`, or `"IconAndTemperature"`). |
| `tempo.wind_speed_unit` | Wind speed unit override (`"Kmh"`, `"Mph"`, or `"Ms"`). |

## Not applied yet

The Qt app currently hardcodes the personal module layout and indicator list.
These are not read from config yet:

- `modules`
- `settings.indicators`
- `settings.battery_format`, `peripheral_battery_format`, indicator formats
- `settings.peripheral_indicators`
- `settings.battery_hide_when_full`, `battery_health`
- `media_player.*` (except `menu_visualizer` and `visualizer_framerate`)
- `tray.*`
- `notifications.*` (except `grouped`)
- `workspaces.*`
- `tempo.*` (except `weather_location`, `weather_indicator`, and `wind_speed_unit`)
- `osd.*`
- `animations.*`
- appearance colors and per-module font sizes beyond success/warning

The full list is in [`qt/TODO.md`](../../qt/TODO.md).
