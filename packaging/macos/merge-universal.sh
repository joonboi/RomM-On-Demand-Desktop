#!/bin/bash
set -euo pipefail

intel=$(realpath "$1")
arm=$(realpath "$2")
mkdir -p "$(dirname "$3")"
output=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")
scripts=$(cd "$(dirname "$0")" && pwd)
app='RomM-On-Demand Desktop.app'
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/intel" "$work/arm" "$work/universal" "$work/relocated"
tar -xzf "$intel" -C "$work/intel"
tar -xzf "$arm" -C "$work/arm"
cmp "$work/intel/source-revisions.txt" "$work/arm/source-revisions.txt"
ditto "$work/intel/$app" "$work/universal/$app"
cp "$work/intel/source-revisions.txt" "$work/universal/"
cp -R "$work/intel/licenses" "$work/universal/"
install -m644 "$4" "$work/universal/licenses/macFUSE.txt"

cd "$work/universal"
while IFS= read -r -d '' binary; do
    if ! file -b "$binary" | grep -q 'Mach-O'; then continue; fi
    test -f "$work/arm/$binary"
    if ! lipo "$binary" -verify_arch x86_64 arm64; then
        lipo -create "$binary" "$work/arm/$binary" -output "$binary.universal"
        chmod "$(stat -f '%Lp' "$binary")" "$binary.universal"
        mv "$binary.universal" "$binary"
    fi
done < <(find "$app" -type f -print0)

if grep -Fxq 'layout=shared-engine-v1' source-revisions.txt; then
    bash "$scripts/sign-release-bundle.sh" "$app"
    if [[ ${ROMM_MACOS_SIGNING_MODE:-DEVELOPER_ID} == DEVELOPER_ID ]]; then
        : "${ROMM_MACOS_NOTARY_PROFILE:?Provision an Apple notarization profile before packaging}"
        ditto -c -k --keepParent "$app" "$work/notarization.zip"
        xcrun notarytool submit "$work/notarization.zip" --keychain-profile "$ROMM_MACOS_NOTARY_PROFILE" --wait
        xcrun stapler staple "$app"
        xcrun stapler validate "$app"
    fi
else
    codesign --force --deep --sign - "$app"
fi
bash "$scripts/validate-bundle.sh" "$app"
ditto -c -k . "$output"
ditto -x -k "$output" "$work/relocated"
cmp source-revisions.txt "$work/relocated/source-revisions.txt"
bash "$scripts/validate-bundle.sh" "$work/relocated/$app"
