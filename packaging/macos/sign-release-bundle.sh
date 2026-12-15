#!/bin/bash
# Sign a locally assembled release artifact using an already provisioned identity.
set -euo pipefail
bundle=$1
mode=${ROMM_MACOS_SIGNING_MODE:-DEVELOPER_ID}

case "$mode" in
    ADHOC)
        sign() {
            codesign --force --sign - "$1"
        }
        ;;
    DEVELOPER_ID)
        : "${ROMM_MACOS_SIGNING_IDENTITY:?Developer ID Application identity is required}"
        : "${ROMM_MACOS_TEAM_ID:?Developer ID team is required}"
        sign() {
            codesign --force --options runtime --timestamp --sign "$ROMM_MACOS_SIGNING_IDENTITY" "$1"
        }
        ;;
    *)
        echo "Unsupported macOS signing mode: $mode" >&2
        exit 1
        ;;
esac
while IFS= read -r -d '' path; do
    # Sign nested libraries and helpers before the main application.
    if [[ "$path" == "$bundle/Contents/MacOS/romm-on-demand-desktop" ]]; then
        continue
    fi
    if file -b "$path" | grep -q 'Mach-O'; then sign "$path"; fi
done < <(find "$bundle/Contents" -type f -print0)
while IFS= read -r -d '' path; do
    sign "$path"
done < <(find "$bundle/Contents" -depth -type d \( -name '*.framework' -o -name '*.app' -o -name '*.xpc' \) -print0)
sign "$bundle"
if [[ "$mode" == DEVELOPER_ID ]]; then
    codesign --verify --deep --strict --all-architectures \
        -R="anchor apple generic and certificate leaf[subject.OU] = \"$ROMM_MACOS_TEAM_ID\"" "$bundle"
else
    codesign --verify --deep --strict --all-architectures "$bundle"
fi
