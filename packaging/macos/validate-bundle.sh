#!/bin/bash
set -euo pipefail

app=$1
test -f "$app/Contents/Info.plist"
test -x "$app/Contents/MacOS/romm-on-demand-desktop"
count=0
while IFS= read -r -d '' binary; do
    if ! file -b "$binary" | grep -q 'Mach-O'; then continue; fi
    count=$((count + 1))
    lipo "$binary" -verify_arch x86_64 arm64
    while IFS= read -r linked; do
        case "$linked" in
            @rpath/*|@loader_path/*|@executable_path/*|/usr/lib/*|/System/Library/*|/usr/local/lib/libfuse3*.dylib) ;;
            /Library/Filesystems/macfuse.fs/Contents/Frameworks/MFMount.framework/Versions/A/MFMount) ;;
            *) echo "$binary links to an undeployed path: $linked" >&2; exit 1 ;;
        esac
    done < <(otool -arch all -L "$binary" | sed -nE 's/^[[:space:]]+(.*) \(compatibility version.*/\1/p')
done < <(find "$app" -type f -print0)
test "$count" -gt 0
codesign --verify --deep --strict "$app"
