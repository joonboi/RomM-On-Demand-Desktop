#!/bin/sh
set -eu

if [ "$(uname -s)" != Linux ]; then
    echo 'This installer requires Linux.' >&2
    exit 1
fi
if [ "$(id -u)" = 0 ]; then
    echo 'Start the installer as the desktop user. It will request permission when needed.' >&2
    exit 1
fi
case "$(uname -m)" in
    x86_64) member=amd64 ;;
    aarch64|arm64) member=arm64 ;;
    *) echo "Unsupported Linux architecture: $(uname -m)" >&2; exit 1 ;;
esac

workspace=$(mktemp -d "${TMPDIR:-/tmp}/romm-installer.XXXXXXXX")
trap 'rm -rf -- "$workspace"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
start=$(awk '/^__ROMM_ARCHIVE__$/ { print NR + 1; exit }' "$0")
test -n "$start"
tail -n +"$start" "$0" | tar -xzf - -C "$workspace" -- "$member"
"$workspace/$member/RomM-Setup" "$@"
exit
__ROMM_ARCHIVE__
