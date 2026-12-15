#!/usr/bin/env bash

set -euo pipefail

if pgrep -f '(^|/)romm-on-demand-desktop( |$)' >/dev/null; then
    echo "Please quit RomM-On-Demand Desktop before uninstalling."
    exit 1
fi

rm -fv \
    "$HOME/.local/bin/romm-on-demand-desktop" \
    "$HOME/.local/share/applications/romm-on-demand-desktop.desktop" \
    "$HOME/.local/share/icons/hicolor/scalable/apps/romm-on-demand-desktop.svg" \
    "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/romm-on-demand-desktop.desktop"

echo "RomM-On-Demand Desktop uninstalled."
echo "Credentials, settings and catalog data have been preserved."
