#!/usr/bin/env bash
set -euo pipefail

platform=$1
destination=$2
version=4.11.0-0-202603231357
case "$platform" in
    linux-amd64)
        repository=linux_x64
        archive=ifw-linux-x64.7z
        checksum=47f3199133a347c27a5063cbcdf526753e0d1abe
        ;;
    linux-arm64)
        repository=linux_arm64
        archive=ifw-linux-arm64.7z
        checksum=52681bcc8ac3c313ed7761e6416f3ebd4b24b181
        ;;
    windows-amd64)
        repository=windows_x86
        archive=ifw-win-x64.7z
        checksum=d8b7596463f3d3215db7eaa25545b5b54cf3b8e9
        ;;
    windows-arm64)
        repository=windows_arm64
        archive=ifw-win-arm64.7z
        checksum=a56e4a50aba72132641e8a1102b7593db59865e7
        ;;
    macos-universal2)
        repository=mac_x64
        version=4.11.0-0-202603311245
        archive=ifw-mac-universal.7z
        checksum=c2b4aade961e4664b7054da7806da158c0a17a85
        ;;
    *) echo "No Qt IFW distribution configured for $platform" >&2; exit 2 ;;
esac
mkdir -p "$destination"
base=https://download.qt.io/online/qtsdkrepository/$repository/ifw/tools_ifw_411/qt.tools.ifw.411
bundle="$destination/tools.7z"
curl -fsSL --retry 3 "$base/${version}$archive" -o "$bundle"
if command -v sha1sum >/dev/null; then
    printf '%s  %s\n' "$checksum" "$bundle" | sha1sum -c -
else
    printf '%s  %s\n' "$checksum" "$bundle" | shasum -a 1 -c -
fi
7z x -y "$bundle" "-o$destination" >/dev/null
