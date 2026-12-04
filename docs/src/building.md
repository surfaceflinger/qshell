# Building

## Nix

```sh
nix build
./result/bin/ashell
```

The flake package is named `ashell`, installs `bin/ashell`, sets
`meta.mainProgram = "ashell"` and reports version `0.12.1`, so the upstream
Home Manager module can use it directly:

```nix
programs.ashell = {
  enable = true;
  package = inputs.qshell.packages.${pkgs.system}.default;
};
```

The wrapper provides the Oxygen and Adwaita icon paths, the Qt SVG and
LayerShellQt plugin paths, Wayland platform selection and `ddcutil` in `PATH`.

## Development shell

```sh
nix develop
cargo build -p ashell-qt
./target/debug/ashell-qt
```

The shell sets `QT6_INCLUDE_DIR`, `QT6_LIB_DIR`, `LAYERSHELLQT_INCLUDE_DIR`,
`LAYERSHELLQT_LIB_DIR`, `QT_PLUGIN_PATH` and `XDG_DATA_DIRS`.

## Without Nix

Install Qt 6.12 development files, LayerShellQt, pkg-config, Rust, PulseAudio,
PipeWire, Wayland, libxkbcommon and udev, then:

```sh
# set QT6_INCLUDE_DIR, QT6_LIB_DIR, LAYERSHELLQT_INCLUDE_DIR and
# LAYERSHELLQT_LIB_DIR as in flake.nix
cargo build -p ashell-qt
```

At runtime the icon and plugin paths must be visible. The flake wrapper is the
supported path; a manual launch needs `XDG_DATA_DIRS` with Oxygen and Adwaita,
and `QT_PLUGIN_PATH` with QtSVG, QtBase and LayerShellQt plugins.
