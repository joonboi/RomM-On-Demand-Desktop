#!/usr/bin/env bash
set -euo pipefail

root=$(realpath "$1")
report="$root/linked-libraries.txt"
cd "$root"
: > "$report"

test -x bin/romm-on-demand-desktop
test -f plugins/platforms/libqxcb.so
test ! -d plugins/sqldrivers
while IFS= read -r -d '' file; do
    [[ $(head -c4 "$file" | od -An -tx1 | tr -d ' \n') == 7f454c46 ]] || continue
    printf '\n=== %s ===\n' "$file" >> "$report"
    dynamic=$(readelf -d "$file")
    while IFS= read -r rpath; do
        case "$rpath" in
            '$ORIGIN'|'$ORIGIN/../lib'|'$ORIGIN/../../lib') ;;
            *) echo "Non-relocatable search path in $file: $rpath" >&2; exit 1 ;;
        esac
    done < <(sed -n 's/.*Library \(rpath\|runpath\): \[\(.*\)\]/\2/p' <<< "$dynamic")
    env -u LD_LIBRARY_PATH -u LD_PRELOAD ldd "$file" >> "$report"
done < <(find bin lib plugins -type f -print0)

if grep -F 'not found' "$report"; then
    echo 'Unresolved Linux runtime dependencies' >&2
    exit 1
fi
# Libraries intended for private deployment must resolve inside the payload.
while IFS= read -r path; do
    if [[ $(realpath "$path") != "$root/lib/"* ]]; then
        echo "Private runtime library resolved externally: $path" >&2
        exit 1
    fi
done < <(sed -nE 's/^[[:space:]]*lib(Qt6|icu|fuse3)[^ ]+ => (.*) \(0x[[:xdigit:]]+\)$/\2/p' "$report")
