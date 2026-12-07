#!/usr/bin/env nix
#!nix shell nixpkgs#libnotify --command bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: ./scripts/test-notifications.sh <preset> [args]

Presets:
  single          One normal notification (Calendar)
  grouped         Multi-app set: 3 Discord, 2 Telegram, 1 Firefox
  actions         2 Mail notifications with Open / Archive action buttons
  replace         1 Downloader notification updated twice in-place
  critical        1 critical Power notification (bypasses DND)
  long            1 CI notification with long summary and multi-line body
  empty-app       1 notification with an empty app name
  flood [count]   Rapidly send [count] (default 12) notifications across 4 apps
  all             Run all non-flood presets above
EOF
}

run_single() {
    notify-send -a "Calendar" -i "office-calendar" \
        "Standup in 10 minutes" \
        "Daily sync in Room B"
}

run_grouped() {
    notify-send -a "Discord" -i "discord" \
        "Alex (#general)" \
        "Did the build finish yet?"
    notify-send -a "Discord" -i "discord" \
        "Sam (#dev)" \
        "Pushed the fix to main"
    notify-send -a "Discord" -i "discord" \
        "Alex (#general)" \
        "Testing on Wayland now"

    notify-send -a "Telegram" -i "telegram" \
        "Mom" \
        "Call me when you are free"
    notify-send -a "Telegram" -i "telegram" \
        "Saved Messages" \
        "Remember to check config.toml"

    notify-send -a "Firefox" -i "firefox" \
        "Download complete" \
        "nixos-unstable.iso finished downloading"
}

run_actions() {
    notify-send -a "Mail" -i "mail-unread" \
        -A "open=Open" -A "archive=Archive" \
        "Invoice #4092" \
        "Payment confirmation attached" >/dev/null 2>&1 &
    notify-send -a "Mail" -i "mail-unread" \
        -A "open=Open" -A "archive=Archive" \
        "PR review requested" \
        "MalpenZibo/ashell #1234" >/dev/null 2>&1 &
}

run_replace() {
    local id
    id=$(notify-send -p -a "Downloader" -i "folder-download" \
        "Downloading archive.tar.zst" \
        "Progress: 10%")
    sleep 0.6
    notify-send -r "$id" -a "Downloader" -i "folder-download" \
        "Downloading archive.tar.zst" \
        "Progress: 65%"
    sleep 0.6
    notify-send -r "$id" -a "Downloader" -i "folder-download" \
        "Download finished" \
        "archive.tar.zst (100%)"
}

run_critical() {
    notify-send -u critical -a "Power" -i "battery-caution" \
        "Battery critically low (5%)" \
        "Plug in a charger soon or the system will suspend."
}

run_long() {
    notify-send -a "CI" -i "dialog-error" \
        "Pipeline #89123 failed on x86_64-linux after 14 minutes in integration-suite" \
        $'Step cargo test --workspace --all-features exited with status 101.\nCheck the build artifacts and full stdout log for details.\nCommit: 9f3c2a1 (main)'
}

run_empty_app() {
    notify-send -a "" \
        "Anonymous daemon notice" \
        "Sent with an empty app_name to test Unknown group fallback."
}

run_flood() {
    local count="${1:-12}"
    if ! [[ "$count" =~ ^[1-9][0-9]*$ ]]; then
        echo "Error: flood count must be a positive integer, got '$count'" >&2
        exit 1
    fi
    local apps=("Discord" "Telegram" "Mail" "Build")
    local icons=("discord" "telegram" "mail-unread" "utilities-terminal")
    local i idx
    for ((i = 1; i <= count; i++)); do
        idx=$(((i - 1) % ${#apps[@]}))
        notify-send -a "${apps[$idx]}" -i "${icons[$idx]}" \
            "${apps[$idx]} event #$i" \
            "Flood test message $i of $count"
        sleep 0.05
    done
}

preset="${1:-}"
case "$preset" in
    "" | -h | --help)
        usage
        exit 0
        ;;
    single)
        run_single
        ;;
    grouped)
        run_grouped
        ;;
    actions)
        run_actions
        ;;
    replace)
        run_replace
        ;;
    critical)
        run_critical
        ;;
    long)
        run_long
        ;;
    empty-app)
        run_empty_app
        ;;
    flood)
        shift
        run_flood "${1:-12}"
        ;;
    all)
        run_single
        run_grouped
        run_actions
        run_replace
        run_critical
        run_long
        run_empty_app
        ;;
    *)
        echo "Unknown preset: $preset" >&2
        usage >&2
        exit 1
        ;;
esac
