#!/usr/bin/env bash
set -euo pipefail

if [ ! -f compile_commands.json ]; then
    echo "compile_commands.json missing; run scripts/prepare-compile-commands.sh" >&2
    exit 1
fi

status=0
find qt/cpp -name '*.cpp' -print0 | xargs -0 -n1 -P"$(nproc)" clang-tidy -p . &
standard_pid=$!
find qt/cpp -name '*.cpp' -print0 | xargs -0 -n 3 -P 4 ./scripts/qt-kde-lint.sh &
kde_pid=$!

wait "$standard_pid" || status=1
wait "$kde_pid" || status=1
exit "$status"
