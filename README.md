# qshell

A Qt Widgets 6.12 status bar for Wayland compositors, with a Rust backend. This
is a rewrite of [ashell](https://github.com/MalpenZibo/ashell): the old iced UI
has been removed and upstream is kept as the behavior and parity reference.

- Layer-shell bar per output.
- Workspaces, clock, privacy, audio, microphone, Bluetooth, network, VPN,
  battery, peripherals and brightness.
- Wi-Fi and Bluetooth lists, password agent, VPN and power menus.
- Battery and peripheral details, charge limit when exposed by UPower.
- Volume, microphone and brightness OSD.
- Custom layer-shell tooltips.
- Qt platform palette and fonts; Oxygen icons with Adwaita fallback.

Missing work is tracked in [`qt/TODO.md`](qt/TODO.md).

## Build

```sh
nix build
./result/bin/ashell
```

Or enter the development shell:

```sh
nix develop
cargo build -p ashell-qt
./target/debug/ashell-qt
```

## Home Manager

The package is named `ashell`, installs `bin/ashell`, sets `meta.mainProgram`
and reports version `0.12.1`, so the upstream Home Manager module accepts it
without changes:

```nix
programs.ashell = {
  enable = true;
  package = inputs.qshell.packages.${pkgs.system}.default;
};
```

The module still writes `$XDG_CONFIG_HOME/ashell/config.toml`, which qshell
reads.

## Repository layout

```
qt/cpp/       Qt Widgets UI
qt/src/       Rust core and C ABI
crates/       UI-agnostic services and i18n
docs/         mdbook developer guide
```

The root Cargo workspace contains the crates and `qt`.

## Configuration

qshell reads `$XDG_CONFIG_HOME/ashell/config.toml`. Supported keys and known
gaps are documented in [`docs/src/configuration.md`](docs/src/configuration.md).

## License

GPL-3.0-or-later, same as upstream ashell.
