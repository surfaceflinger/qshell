# qshell project context

qshell is a Qt Widgets 6.12 status bar for Wayland compositors with a Rust
backend. The UI and services run in one process behind a small C ABI with JSON
events. The old iced UI has been removed; upstream
[ashell](https://github.com/MalpenZibo/ashell) is the behavior and parity
reference.

## Quick reference

```bash
nix develop                  # Qt, LayerShellQt, Rust, clang tools
nix build                    # package at result/bin/ashell
cargo build -p ashell-qt     # development binary at target/debug/ashell-qt
make check                   # fmt, check, clippy, tests, clang-tidy
make lint-cpp                # regenerate compile_commands and run clang-tidy
make build                   # release build
make start                   # run target/release/ashell-qt
```

The binary is `ashell-qt` in Cargo. The Nix package installs it as `ashell`.

## Layout

```
qt/cpp/
├── main.cpp                 C ABI entry and event dispatch
├── config.*                 startup config
├── theme.*                  palette helpers
├── ffi.h                    Rust C ABI declarations
├── app/                     Shell, Bar, OSD
├── components/              shared widgets, icons, tooltips, dialog
└── modules/
    ├── workspaces.*
    ├── tempo.*
    ├── privacy.*
    └── settings/            Settings popup plus audio, network, bluetooth,
                             power and brightness panels
qt/src/                      Rust core and service glue
crates/ashell-services/      UI-agnostic backend services
crates/ashell-i18n/          localization crate
docs/                        mdbook developer guide
```

The root Cargo workspace contains `crates/*` and `qt`. `qt/Cargo.toml` is a
workspace member, not a separate workspace.

## Architecture

- `Shell` owns one `Bar` and one `Osd` per screen and routes JSON events.
- `Bar` composes `Workspaces`, `Tempo`, `Privacy`, indicators and `Settings`.
- `Settings` is a `Qt::Popup`; its panels are separate QWidget classes.
- `ashell-services` owns D-Bus, PulseAudio, NetworkManager, BlueZ, UPower,
  brightness and privacy. `qt/src` adapts those services to the C ABI.
- C++ calls Rust through `qt/cpp/ffi.h`; Rust calls C++ through
  `ashell_qt_core_start(callback)`.

## UI rules

- Use the Qt platform palette and fonts. Do not hardcode colors or font sizes
  unless ashell behavior requires it.
- Icons come from Oxygen first, with Adwaita as the Qt fallback. Add an icon
  name to a list rather than loading a file directly.
- Do not use Qt tooltips: they do not map from a layer-shell bar. Use the custom
  `Tooltip` layer surface and its row API.
- The bar is `LayerTop` with keyboard interactivity `None`; the settings popup
  switches it to `OnDemand` while open.
- Keep settings panels self-contained. Service data setters belong on the panel,
  not in `Settings`.
- The settings popup sizes itself from panel content; call the panel `onResized`
  callback when visibility changes.

## Backend rules

- Put reusable service logic in `crates/ashell-services`, not `qt/src`.
- Keep blocking D-Bus/process work off the Qt event loop.
- New events need a Rust JSON message, a `Shell::handleEvent` branch and a
  `Bar`/module setter.
- Config is read once at startup. Hot reload is not implemented.
- The app reads `$XDG_CONFIG_HOME/ashell/config.toml`; only the keys in
  `docs/src/configuration.md` are applied.

## Verification

- Never take screenshots. Do not run `grim`, `wayshot`, `import`, or any other
  screen capture tool.
- After a UI change, give the user a numbered, step-by-step smoke-test guide
  that covers every changed case, including edge cases and negative cases.
- Wait for the user's result before making further UI changes.
- Do not run `make check` while iterating on UI or design. Run targeted builds
  only when needed, then run the full check once the user confirms the design
  and implementation is being finalized.

## Tooling

- Rust: `cargo fmt`, `cargo clippy --workspace --all-targets -- -D warnings`.
- C++: KDE style in `.clang-format`; clang-tidy checks in `.clang-tidy`.
- `qt-kde-lint` runs a second clang-tidy pass with Qt/KDE-specific rules:
  `scripts/qt-kde-lint.sh .`.
- `zizmor` audits GitHub Actions and Dependabot configuration; workflows pin
  actions to commit hashes and checkout disables credential persistence.
- Qt agent skills live in `.agents/skills/`: `qt-cpp-review`, `qt-cpp-docs`,
  `qt-ui-design`. `make lint-qt` runs the review skill's deterministic linter.
- `make check` is the gate. It runs clang-format dry-run, cargo fmt/check,
  clippy, tests, standard clang-tidy, qt-kde-lint, zizmor and the Qt review
  linter.
- `clang-tidy` needs `compile_commands.json`; `make lint-cpp` creates it with
  `bear`. Do not commit it.
- qt-kde-lint requires clang-tidy 23; the dev shell and flake input provide it.

## Packaging

- The flake package is `ashell`, version `0.12.1`, binary `bin/ashell`,
  `meta.mainProgram = "ashell"`, so the upstream Home Manager module accepts it:
  `programs.ashell.package = inputs.qshell.packages.${pkgs.system}.default;`.
- The wrapper supplies Oxygen/Adwaita data dirs, Qt SVG and LayerShellQt plugin
  paths, Wayland platform selection and `ddcutil` in `PATH`.
- Do not rename the installed binary without updating `meta.mainProgram` and the
  Home Manager contract.

## Documentation

- `README.md`: user-facing build, Home Manager and status.
- `docs/`: mdbook developer guide.
- `qt/TODO.md`: maintained parity list. Update it when a missing feature lands.
- Upstream ashell remains the reference for config keys and behavior.

## Git

Commit format: `<type>(<optional-scope>): <subject>`.
Types: `feat`, `fix`, `docs`, `chore`, `style`, `refactor`, `perf`, `ci`.

Branch prefixes: `feat/`, `fix/`, `chore/`, `docs/`, `refactor/`, `style/`.
Never push unless explicitly asked.

Add `Assisted-by: OpenCode:<model>` at the bottom of commit messages, and wrap
bodies at 72 columns.
