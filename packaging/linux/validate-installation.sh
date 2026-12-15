#!/usr/bin/env bash
# This script runs only inside a disposable Debian 13 Actions container.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends fuse3 ca-certificates libatomic1 libbz2-1.0 \
    libdbus-1-3 libegl1 libfontconfig1 libfreetype6 libgl1 libglib2.0-0t64 liblzma5 \
    libice6 libsm6 libopengl0 libstdc++6 libx11-6 libzstd1

useradd --create-home rommtest
profile=/home/rommtest
target="$profile/.local/opt/RomM Test"
config=$profile/.config/RomM-On-Demand
runuser -u rommtest -- mkdir -p "$config"
printf 'retained during uninstall\n' | runuser -u rommtest -- tee "$config/test-settings" >/dev/null

as_user() {
    runuser -u rommtest -- env QT_QPA_PLATFORM=minimal "$@"
}

as_user /candidate/RomM-Setup install --root "$target" --accept-licenses --confirm-command --default-answer
test -x "$target/bin/romm-on-demand-desktop"
test -x "$target/RomM-Maintenance"
test "$(readlink "$profile/.local/bin/romm-on-demand-desktop")" = "$target/bin/romm-on-demand-desktop"
test -f "$profile/.local/share/applications/app.romm.ondemand.desktop.desktop"
test -f "$profile/.local/share/icons/hicolor/scalable/apps/romm-on-demand-desktop.svg"
cmp /candidate/source-revisions.txt "$target/source-revisions.txt"

as_user "$target/RomM-Maintenance" purge --confirm-command --default-answer
test ! -e "$target/bin/romm-on-demand-desktop"
test ! -L "$profile/.local/bin/romm-on-demand-desktop"
test ! -e "$profile/.local/share/applications/app.romm.ondemand.desktop.desktop"
test ! -e "$profile/.local/share/applications/app.romm.ondemand.maintenance.desktop"
test ! -e "$profile/.local/share/icons/hicolor/scalable/apps/romm-on-demand-desktop.svg"
grep -Fx 'retained during uninstall' "$config/test-settings"
dpkg-query -W -f='${db:Status-Status}\n' fuse3 | grep -Fx installed
