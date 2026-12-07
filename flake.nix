{
  description = "Qt status bar for Wayland compositors";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable-small";
    rust-overlay = {
      url = "github:oxalica/rust-overlay";
      inputs.nixpkgs.follows = "nixpkgs";
    };
    qt-kde-lint = {
      url = "github:arran4/qt-kde-lint";
      flake = false;
    };
  };

  outputs =
    {
      nixpkgs,
      rust-overlay,
      qt-kde-lint,
      ...
    }:
    let
      systems = nixpkgs.lib.systems.flakeExposed;
      forAllSystems = nixpkgs.lib.genAttrs systems;
      perSystem =
        system:
        let
          pkgs = import nixpkgs {
            inherit system;
            overlays = [ (import rust-overlay) ];
          };
          lib = pkgs.lib;
          qt = pkgs.qt6;
          layerShell = pkgs.kdePackages.layer-shell-qt;
          oxygen = pkgs.kdePackages.oxygen-icons;
          adwaita = pkgs.adwaita-icon-theme;
          runtimeDeps = [ pkgs.ddcutil ];

          ashell = pkgs.rustPlatform.buildRustPackage {
            pname = "ashell";
            version = "0.12.1";

            src = lib.cleanSourceWith {
              src = ./.;
              filter =
                path: _type:
                let
                  name = baseNameOf path;
                in
                !(builtins.elem name [
                  "target"
                  "result"
                  ".git"
                ]);
            };

            cargoLock.lockFile = ./Cargo.lock;
            cargoBuildFlags = [
              "--package"
              "ashell-qt"
            ];
            cargoTestFlags = [
              "--package"
              "ashell-qt"
            ];

            env = {
              QT6_INCLUDE_DIR = "${qt.qtbase}/include";
              QT6_LIB_DIR = "${qt.qtbase}/lib";
              LAYERSHELLQT_INCLUDE_DIR = "${lib.getDev layerShell}/include";
              LAYERSHELLQT_LIB_DIR = "${lib.getLib layerShell}/lib";
            };

            nativeBuildInputs = [
              pkgs.pkg-config
              pkgs.makeWrapper
              pkgs.autoPatchelfHook
              qt.wrapQtAppsHook
              pkgs.rustPlatform.bindgenHook
            ];

            buildInputs = [
              pkgs.aws-lc
              qt.qtbase
              qt.qtsvg
              layerShell
              pkgs.libpulseaudio
              pkgs.pipewire
              pkgs.wayland
              pkgs.udev
              pkgs.libxkbcommon
            ];

            installPhase = ''
              runHook preInstall
              install -Dm755 "$(find target -type f -path '*/release/ashell-qt' | head -n1)" $out/bin/ashell
              runHook postInstall
            '';

            qtWrapperArgs = [
              "--prefix PATH : ${lib.makeBinPath runtimeDeps}"
              "--prefix XDG_DATA_DIRS : ${oxygen}/share:${adwaita}/share"
              "--prefix QT_PLUGIN_PATH : ${qt.qtbase}/lib/qt-6/plugins:${qt.qtsvg}/lib/qt-6/plugins:${layerShell}/lib/qt-6/plugins"
              "--set QT_QPA_PLATFORM wayland"
            ];

            meta = {
              description = "A ready to go status bar for Wayland compositors";
              homepage = "https://github.com/MalpenZibo/ashell";
              license = lib.licenses.gpl3Plus;
              mainProgram = "ashell";
              platforms = lib.platforms.linux;
            };
          };

          devShell = pkgs.mkShell {
            buildInputs = [
              pkgs.rust-bin.stable.latest.default
              pkgs.rust-analyzer
              pkgs.pkg-config
              pkgs.bear
              pkgs.llvmPackages_23.clang-tools
              pkgs.python3
              pkgs.zizmor
              pkgs.ddcutil
              qt.qtbase
              qt.qtsvg
              layerShell
              pkgs.libpulseaudio
              pkgs.pipewire
              pkgs.wayland
              pkgs.udev
              pkgs.libxkbcommon
              pkgs.rustPlatform.bindgenHook
            ];

            shellHook = ''
              export QT6_INCLUDE_DIR="${qt.qtbase}/include"
              export QT6_LIB_DIR="${qt.qtbase}/lib"
              export LAYERSHELLQT_INCLUDE_DIR="${lib.getDev layerShell}/include"
              export LAYERSHELLQT_LIB_DIR="${lib.getLib layerShell}/lib"
              export QT_PLUGIN_PATH="${qt.qtbase}/lib/qt-6/plugins:${qt.qtsvg}/lib/qt-6/plugins:${layerShell}/lib/qt-6/plugins''${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
              export XDG_DATA_DIRS="${oxygen}/share:${adwaita}/share''${XDG_DATA_DIRS:+:$XDG_DATA_DIRS}"
              export QT_QPA_PLATFORM=wayland
              export QT_KDE_LINT_DIR="${qt-kde-lint}"
            '';
          };
        in
        {
          packages = {
            default = ashell;
            ashell = ashell;
          };
          devShells.default = devShell;
          checks.default = ashell;
          formatter = pkgs.nixfmt-rfc-style;
        };
    in
    {
      packages = forAllSystems (system: (perSystem system).packages);
      devShells = forAllSystems (system: (perSystem system).devShells);
      checks = forAllSystems (system: (perSystem system).checks);
      formatter = forAllSystems (system: (perSystem system).formatter);
    };
}
