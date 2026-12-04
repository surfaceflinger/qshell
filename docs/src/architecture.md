# Architecture

## Process model

`ashell-qt` is one process:

- Rust owns D-Bus, PulseAudio, UPower, NetworkManager, BlueZ, brightness,
  privacy, compositor state and configuration.
- C++/Qt owns the windows, widgets, icons and layout.
- Rust pushes JSON events to C++ through `ashell_qt_core_start(callback)`.
- C++ calls Rust through functions declared in `qt/cpp/ffi.h`.

The event names match the old ashell service messages: `workspaces`, `audio`,
`power`, `network`, `bluetooth`, `privacy`, `brightness`, `airplane`, `idle`,
`wifi_password`.

## Surfaces

- Bar: `LayerTop`, anchored to the top or bottom edge, exclusive zone equal to
  its height.
- Quick settings: a `Qt::Popup` owned by the bar.
- OSD: `LayerOverlay`, bottom center.
- Confirmation dialog: `LayerOverlay`, centered.
- Tooltip: `LayerOverlay`, right-aligned below or above the bar.

## Source layout

```
qt/
├── cpp/
│   ├── main.cpp              C ABI entry and event dispatch
│   ├── config.*              parsed startup config
│   ├── theme.*               palette helpers
│   ├── ffi.h                 Rust C ABI declarations
│   ├── app/                  Shell, Bar, OSD
│   ├── components/           shared widgets, icons, tooltip
│   └── modules/
│       ├── workspaces.*
│       ├── tempo.*
│       ├── privacy.*
│       └── settings/         Settings popup and its panels
└── src/                      Rust core and service glue
```

`build.rs` compiles every `.cpp` under `cpp/` and links Qt and LayerShellQt.
