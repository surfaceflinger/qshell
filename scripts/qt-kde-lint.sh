#!/usr/bin/env bash
set -euo pipefail

: "${QT_KDE_LINT_DIR:?run inside nix develop}"

build_dir="${QT_KDE_LINT_BUILD_DIR:-.}"

if [ "$#" -eq 0 ]; then
    set -- qt/cpp
fi

exec python3 "$QT_KDE_LINT_DIR/tools/run.py" \
    --build-dir "$build_dir" \
    --clang-tidy clang-tidy \
    --cpp-paths "$@"
