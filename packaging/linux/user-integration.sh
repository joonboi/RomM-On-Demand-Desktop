#!/usr/bin/env bash
set -euo pipefail

operation=$1
target=$2
state=$target/installer/integration
binary=$target/bin/romm-on-demand-desktop
launcher=$HOME/.local/bin/romm-on-demand-desktop

set_paths() {
    data=$1
    entry=$data/applications/app.romm.ondemand.desktop.desktop
    maintenance=$data/applications/app.romm.ondemand.maintenance.desktop
    icon=$data/icons/hicolor/scalable/apps/romm-on-demand-desktop.svg
}

# Desktop Entry Exec values use both string and argument escaping.
desktop_path() {
    printf '%s' "$1" | sed 's/\\/\\\\\\\\/g; s/["`$]/\\\\&/g; s/%/%%/g'
}

remove_owned_file() {
    local expected=$1 destination=$2
    if [[ -f "$destination" && ! -L "$destination" ]] && cmp -s "$expected" "$destination"; then
        unlink "$destination"
    fi
}

autostart="${XDG_CONFIG_HOME:-$HOME/.config}/autostart/app.romm.ondemand.first-login.desktop"

case "$operation" in
    schedule-login)
        [[ -d "$state" && ! -L "$state" ]]
        mkdir -p "$(dirname "$autostart")"
        printf '[Desktop Entry]\nType=Application\nName=RomM-On-Demand Desktop (first login)\nExec=/bin/bash "%s" launch-once "%s"\nTerminal=false\n' \
            "$(desktop_path "$target/installer/user-integration.sh")" "$(desktop_path "$target")" > "$state/first-login"
        if [[ -e "$autostart" || -L "$autostart" ]]; then
            cmp -s "$state/first-login" "$autostart" || exit 1
        else
            (umask 022; set -o noclobber; cat "$state/first-login" > "$autostart")
        fi
        ;;
    launch-once)
        [[ -f "$state/first-login" && ! -L "$state/first-login" ]]
        remove_owned_file "$state/first-login" "$autostart"
        exec "$binary"
        ;;
    install)
        set_paths "${XDG_DATA_HOME:-$HOME/.local/share}"
        for path in "$target" "$data"; do
            [[ "$path" == /* && "$path" != *$'\n'* && "$path" != *$'\r'* ]]
        done
        for path in "$launcher" "$entry" "$maintenance" "$icon" "$state"; do
            if [[ -e "$path" || -L "$path" ]]; then
                echo "An existing file is using the installer location $path." >&2
                exit 1
            fi
        done
        mkdir -m700 "$state"
        created=()
        rollback() {
            local result=$?
            if ((result != 0)); then
                for path in "${created[@]}"; do unlink "$path" || true; done
                rm -rf -- "$state"
            fi
        }
        trap rollback EXIT

        printf '%s\n' "$data" > "$state/data-path"
        sed "s|^Exec=.*|Exec=\"$(desktop_path "$binary" | sed 's/[&|\\]/\\&/g')\"|" \
            "$target/romm-on-demand-desktop.desktop" > "$state/desktop"
        printf '[Desktop Entry]\nType=Application\nName=RomM-On-Demand Desktop Maintenance\nExec="%s"\nIcon=romm-on-demand-desktop\nTerminal=false\nCategories=Utility;\n' \
            "$(desktop_path "$target/RomM-Maintenance")" > "$state/maintenance"
        cp "$target/romm-on-demand-desktop.svg" "$state/icon"

        mkdir -p "$(dirname "$launcher")" "$(dirname "$entry")" "$(dirname "$icon")"
        for pair in desktop maintenance icon; do
            case "$pair" in
                desktop) path=$entry ;;
                maintenance) path=$maintenance ;;
                icon) path=$icon ;;
            esac
            (umask 022; set -o noclobber; cat "$state/$pair" > "$path")
            created+=("$path")
        done
        ln -s -- "$binary" "$launcher"
        created+=("$launcher")
        ;;
    remove)
        [[ -d "$state" && ! -L "$state" ]] || exit 0
        set_paths "$(cat "$state/data-path")"
        if [[ $(readlink "$launcher" || true) == "$binary" ]]; then unlink "$launcher"; fi
        remove_owned_file "$state/desktop" "$entry"
        remove_owned_file "$state/maintenance" "$maintenance"
        remove_owned_file "$state/icon" "$icon"
        if [[ -f "$state/first-login" ]]; then
            remove_owned_file "$state/first-login" "$autostart"
        fi
        rm -f -- "$target/installer/session-restart-required.txt"
        rm -rf -- "$state"
        ;;
    *) exit 2 ;;
esac
