# Introduction

qshell is a Qt Widgets 6.12 rewrite of the ashell status bar. The UI is C++/Qt,
the backend services are Rust, and the two live in one process behind a small
C ABI with JSON events.

The old iced UI has been removed. The upstream ashell repository remains the
reference for behavior, configuration keys and parity work.

Current scope:

- One layer-shell bar per output.
- Workspaces, clock, privacy indicators and the personal indicator set.
- Wi-Fi, Bluetooth, VPN, audio, brightness, power, battery and peripherals.
- Volume and brightness OSD.
- Custom layer-shell tooltips instead of Qt tooltips.

Missing work is tracked in [`qt/TODO.md`](../../qt/TODO.md).
