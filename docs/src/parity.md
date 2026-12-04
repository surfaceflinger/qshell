# Parity

Upstream ashell is the reference for behavior and configuration. The Qt rewrite
tracks parity in [`qt/TODO.md`](../../qt/TODO.md).

## Personal config

The bar currently covers the personal module layout except:

- MediaPlayer
- Notifications and DND
- More buttons for Wi-Fi, VPN, Bluetooth and audio output
- Workspace `NameAndIcons`
- Tempo calendar
- Battery percentage text
- Airplane and idle OSD
- Animations

## Complete ashell parity

Everything above, plus the modules and settings the personal config does not
use: keyboard layout/locks/submap, window title, system info, updates, minimap,
custom modules, weather, full Settings panels, audio device/port pickers,
keyboard backlight, full appearance controls, translations and the complete IPC
surface.

See `qt/TODO.md` for the maintained list.
