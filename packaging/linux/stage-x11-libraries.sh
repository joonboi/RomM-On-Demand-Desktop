#!/usr/bin/env bash
set -euo pipefail
library_dir=$1
license_dir=$2
mkdir -p "$library_dir" "$license_dir"
while read -r name path; do
    case "$name" in
        libxcb*.so.*|libxkbcommon*.so.*|libX11-xcb.so.*)
            install -m644 "$path" "$library_dir/$name"
            patchelf --set-rpath '$ORIGIN' "$library_dir/$name"
            package=$(dpkg-query -S "$path" 2>/dev/null | sed -n '1s/: .*//p') || true
            if [[ -z "$package" ]]; then
                package=$(dpkg-query -S "/usr$path" 2>/dev/null | sed -n '1s/: .*//p') || true
            fi
            test -n "$package"
            install -m644 "/usr/share/doc/${package%%:*}/copyright" "$license_dir/${package%%:*}.txt"
            ;;
    esac
done < <(ldconfig -p | awk '/=>/ && !seen[$1]++ { print $1, $NF }')
