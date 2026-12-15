#!/usr/bin/env bash
set -euo pipefail

output=$(cd "$1" && pwd)
qt_version=$2
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
for module in qtbase qtsvg; do
    git clone --quiet --depth 1 --filter=blob:none --sparse --branch "v$qt_version" \
        "https://github.com/qt/$module.git" "$work/$module"
    git -C "$work/$module" sparse-checkout set LICENSES
    cp -R "$work/$module/LICENSES" "$output/$module"
done

if [[ ${RUNNER_OS:-} == Linux ]]; then
    for library in "$(dirname "$output")"/lib/libicuuc.so.*; do
        [[ -f "$library" ]] || continue
        major=${library##*.}
        curl -fsSL --retry 3 "https://raw.githubusercontent.com/unicode-org/icu/maint/maint-$major/icu4c/LICENSE" \
            -o "$output/ICU.txt"
        break
    done
fi
