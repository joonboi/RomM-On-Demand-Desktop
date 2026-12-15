#!/usr/bin/env bash
set -euo pipefail

directory=$(realpath "$1")
output=$(realpath -m "$2")

verify_machine() {
    local executable=$1 expected=$2
    test -x "$executable"
    LC_ALL=C readelf -h "$executable" | awk -F: -v expected="$expected" '
        /^[[:space:]]*Machine:/ {
            sub(/^[[:space:]]+/, "", $2)
            found = ($2 == expected)
        }
        END { exit !found }
    ' || {
        echo "Expected $expected ELF installer: $executable" >&2
        exit 1
    }
}

verify_machine "$directory/amd64/RomM-Setup" 'Advanced Micro Devices X86-64'
verify_machine "$directory/arm64/RomM-Setup" 'AArch64'
cat packaging/linux/installer-bootstrap.sh > "$output"
tar -czf - -C "$directory" amd64 arm64 >> "$output"
chmod 755 "$output"
