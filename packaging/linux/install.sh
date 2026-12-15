#!/usr/bin/env bash
set -Eeuo pipefail

# Use consistent bytewise sorting for all package inventories
# and comparisons, regardless of the user's system locale.
export LC_ALL=C

[[ $EUID != 0 ]] || { echo 'Run as your normal desktop user, not root.'; exit 1; }
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PREFIX="$HOME/.local"
STATE="${XDG_STATE_HOME:-$HOME/.local/state}/romm-installer"
mkdir -p "$STATE"
LOG="$STATE/install-$(date +%Y%m%d-%H%M%S).log"
USE_COLOR=0

if [[ -t 1 && -z "${NO_COLOR:-}" &&
      "${TERM:-dumb}" != dumb ]]; then
    USE_COLOR=1
fi

exec > >(tee -a "$LOG") 2>&1
WORK=$(mktemp -d)
SUCCESS=0
PUBLISHED=0
FILES=(bin/romm-on-demand-desktop share/applications/romm-on-demand-desktop.desktop share/icons/hicolor/scalable/apps/romm-on-demand-desktop.svg)
finish() {
  rc=$?
  if (( ! SUCCESS && PUBLISHED )); then
    for f in "${FILES[@]}"; do
      if [[ -e "$WORK/backup/$f" ]]; then cp -a "$WORK/backup/$f" "$PREFIX/$f"; else rm -f "$PREFIX/$f"; fi
    done
  fi
  rm -rf -- "$WORK"
  echo "Installation log: $LOG"
  if (( ! SUCCESS )); then echo 'Installation failed or cancelled. Added system packages may remain; see log.'; fi
  return "$rc"
}
trap finish EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
printf '\n'
if (( USE_COLOR )); then
    printf '\033[34m       /\\   /\\\n        \\ / /\n\033[35m      .-------.\n     /  +   o  \\\n     \\_______/\n\033[32m         >\n\033[0m'
else
    printf '       /\\   /\\\n        \\ / /\n      .-------.\n     /  +   o  \\\n     \\_______/\n         >\n'
fi
printf '  RomM-On-Demand Desktop\n  Linux installer\n\n'
case $(uname -m) in x86_64|aarch64) ;; *) echo 'Unsupported architecture'; exit 1;; esac
if pgrep -u "$UID" -x romm-on-demand- >/dev/null 2>&1 || pgrep -u "$UID" -f '(^|/)romm-on-demand-desktop( |$)' >/dev/null; then echo 'Quit the desktop application first.'; exit 1; fi
. /etc/os-release
case " $ID ${ID_LIKE:-} " in
 *debian*|*ubuntu*|*raspbian*) FAMILY=debian;;
 *fedora*) FAMILY=fedora;;
 *arch*) FAMILY=arch;;
 *) echo "Unsupported distribution: $ID"; exit 1;;
esac
snapshot() {
 case $FAMILY in
 debian) dpkg-query -W -f='${db:Status-Abbrev} ${Package}\n' | awk '$1=="ii" {print $2}' | sort -u;;
 fedora) rpm -qa --qf '%{NAME}\n' | sort -u;;
 arch) pacman -Qq | sort -u;;
 esac
}
snapshot > "$WORK/before"
cp "$WORK/before" "$STATE/packages-before.txt"
case $FAMILY in
 debian) apt-mark showmanual | sort -u > "$WORK/manual";;
 fedora) dnf repoquery --userinstalled --qf '%{name}' | sort -u > "$WORK/manual";;
 arch) pacman -Qqe | sort -u > "$WORK/manual";;
esac
cp "$WORK/manual" "$STATE/manual-before.txt"
install_packages() {
 case $FAMILY in
 debian) sudo apt-get install --no-upgrade "$@";;
 fedora) sudo dnf install "$@";;
 arch) sudo pacman -S --needed "$@";;
 esac
}
source "$ROOT/packaging/common/linux-packages.conf"
case $FAMILY in
 debian) BUILD=("${DEBIAN_BUILD[@]}"); RUNTIME=("${DEBIAN_RUNTIME[@]}");;
 fedora) BUILD=("${FEDORA_BUILD[@]}"); RUNTIME=("${FEDORA_RUNTIME[@]}");;
 arch) BUILD=("${ARCH_BUILD[@]}"); RUNTIME=("${ARCH_RUNTIME[@]}");;
esac
BASE_RUNTIME=("${RUNTIME[@]}")
source "$ROOT/packaging/linux/package-transaction.sh"

prepare_dependencies

snapshot > "$WORK/after"
comm -13 "$WORK/before" "$WORK/after" > "$STATE/packages-added.txt"

JOBS=$(nproc)
MEM=$(awk '/MemAvailable:/ {print $2}' /proc/meminfo)
LIMIT=$(( MEM / 786432 ))
(( LIMIT >= 1 )) || LIMIT=1
(( JOBS <= LIMIT )) || JOBS=$LIMIT
printf 'Building with %s parallel job(s)\n' "$JOBS"
cmake -S "$ROOT/source/engine" -B "$WORK/engine" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$WORK/sdk"
cmake --build "$WORK/engine" --parallel "$JOBS"
cmake --install "$WORK/engine"
cmake -S "$ROOT/source/desktop" -B "$WORK/desktop" -DCMAKE_BUILD_TYPE=Release -DROMM_DESKTOP_PRODUCTION=ON -DCMAKE_PREFIX_PATH="$WORK/sdk" -DCMAKE_INSTALL_PREFIX="$WORK/stage"
cmake --build "$WORK/desktop" --parallel "$JOBS"
cmake --install "$WORK/desktop"
BIN="$WORK/stage/bin/romm-on-demand-desktop"

source "$ROOT/packaging/linux/package-cleanup.sh"

QT_RUNTIME_PLUGINS="$(find_qt_plugins)"

verify_runtime "$BIN"
source "$ROOT/packaging/linux/package-reasons.sh"

cleanup_packages "$BIN"
restore_existing_package_reasons
verify_runtime "$BIN"

for f in "${FILES[@]}"; do
 [[ -f "$WORK/stage/$f" ]]
 if [[ -e "$PREFIX/$f" ]]; then mkdir -p "$WORK/backup/$(dirname "$f")"; cp -a "$PREFIX/$f" "$WORK/backup/$f"; fi
done
PUBLISHED=1
for f in "${FILES[@]}"; do
 mkdir -p "$PREFIX/$(dirname "$f")"
 cp -a "$WORK/stage/$f" "$PREFIX/$f"
done
SUCCESS=1
echo 'RomM-On-Demand Desktop installed successfully.'
