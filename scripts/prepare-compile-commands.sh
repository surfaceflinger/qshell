#!/usr/bin/env bash
set -euo pipefail

stale=0
if [ ! -f compile_commands.json ]; then
    stale=1
elif [ -n "$(find qt/cpp qt/build.rs qt/Cargo.toml Cargo.toml -newer compile_commands.json -print -quit 2>/dev/null)" ]; then
    stale=1
fi

if [ "$stale" -eq 1 ]; then
    touch qt/cpp/main.cpp
    bear -- cargo check -p ashell-qt
fi
