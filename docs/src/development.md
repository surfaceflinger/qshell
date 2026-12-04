# Development

## Rules

- Backend behavior belongs in `crates/ashell-services` or `qt/src`.
- UI behavior belongs in `qt/cpp`.
- Never block the Qt event loop on a D-Bus or process call.
- Keep new UI modules under `qt/cpp/modules/`.
- Reuse `ashell-services` instead of duplicating D-Bus code.
- Use the Qt platform palette and fonts. Do not hardcode colors or font sizes
  unless the old ashell behavior requires it.

## Adding a service event

1. Add or reuse a message in the Rust core.
2. Serialize it as JSON with a `type` field.
3. Add a branch in `Shell::handleEvent`.
4. Forward the data to each `Bar` and then to the owning module.
5. Update the C++ header and, if needed, the C ABI in `qt/cpp/ffi.h`.

## Adding a module

1. Create `qt/cpp/modules/<name>.h` and `.cpp`.
2. Keep the widget self-contained; expose setters for service data.
3. Add it to `Bar` or the settings popup.
4. Add its service event to `Shell` if it needs one.
5. Update `docs/src/architecture.md` and `qt/TODO.md` when parity changes.

## Checks

```sh
cargo fmt --all -- --check
cargo clippy --workspace --all-targets -- -D warnings
cargo test --workspace --all-features
nix build
make lint-cpp
```

C++ formatting uses KDE's `.clang-format`. `make lint-cpp` regenerates
`compile_commands.json` with `bear`, runs the project `.clang-tidy` checks and
then the Qt/KDE-specific `qt-kde-lint` rules (clang-tidy 23). `make lint-actions`
runs `zizmor` over the GitHub workflows and Dependabot config. `make lint-qt`
runs the Qt agent-skills C++ review linter.
