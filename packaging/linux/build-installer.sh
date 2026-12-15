#!/usr/bin/env bash

set -Eeuo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

source "$ROOT/packaging/common/dependencies.conf"

OUTPUT_DIR="${ROMM_OUTPUT_DIR:-$ROOT/dist}"
OUTPUT="$OUTPUT_DIR/RomM-On-Demand-Desktop-Linux.run"

for cmd in curl git makeself tar gzip sha256sum; do
    command -v "$cmd" >/dev/null || {
        echo "Required build tool missing: $cmd" >&2
        exit 1
    }
done

WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT

PAYLOAD="$WORK/payload"

mkdir -p \
    "$PAYLOAD/source/engine" \
    "$PAYLOAD/source/desktop" \
    "$PAYLOAD/packaging/common" \
    "$PAYLOAD/packaging/linux" \
    "$OUTPUT_DIR"

echo "Discovering latest stable engine release..."

ROMM_ENGINE_TAG="$(curl -fsSL -o /dev/null -w '%{url_effective}' \
    https://github.com/joonboi/RomM-On-Demand/releases/latest)"
ROMM_ENGINE_TAG="${ROMM_ENGINE_TAG##*/}"

[[ "$ROMM_ENGINE_TAG" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || {
    echo "Unable to identify a stable engine release." >&2
    exit 1
}

ENGINE_VERSION="${ROMM_ENGINE_TAG#v}"

[[ "$(printf '%s\n' "$ROMM_ENGINE_MIN" "$ENGINE_VERSION" | sort -V | head -n 1)" == "$ROMM_ENGINE_MIN" ]] || {
    echo "Published engine is below the required minimum." >&2
    exit 1
}

echo "Retrieving published engine $ROMM_ENGINE_TAG..."

git -c advice.detachedHead=false clone --depth 1 --branch "$ROMM_ENGINE_TAG" --single-branch \
    "$ROMM_ENGINE_REPOSITORY" "$WORK/engine"

ENGINE_REV="$(git -C "$WORK/engine" rev-parse HEAD)"

echo "Exporting published native engine..."

git -C "$WORK/engine" archive HEAD \
    CMakeLists.txt cmake include src LICENSE |
    tar -xf - -C "$PAYLOAD/source/engine"

echo "Retrieving committed Desktop source..."
DESKTOP_REMOTE="$(git -C "$ROOT" remote get-url origin)"
DESKTOP_REF="${ROMM_DESKTOP_REF:-$(git -C "$ROOT" branch --show-current)}"
[[ -n "$DESKTOP_REF" ]] || { echo 'Set ROMM_DESKTOP_REF for detached builds.' >&2; exit 1; }
git clone --depth 1 --single-branch --branch "$DESKTOP_REF" "$DESKTOP_REMOTE" "$WORK/desktop"
DESKTOP_REV="$(git -C "$WORK/desktop" rev-parse HEAD)"
echo "Exporting desktop application at $DESKTOP_REV..."

git -C "$WORK/desktop" archive HEAD \
    CMakeLists.txt assets platforms src \
    packaging/linux/romm-on-demand-desktop.desktop |
    tar -xf - -C "$PAYLOAD/source/desktop"

for file in dependencies.conf linux-packages.conf linux-minimums.conf; do
    cp "$WORK/desktop/packaging/common/$file" \
       "$PAYLOAD/packaging/common/"
done

for file in install.sh check-dependencies.sh package-versions.sh package-plan.sh package-transaction.sh package-reasons.sh package-cleanup.sh uninstall.sh; do
    cp "$WORK/desktop/packaging/linux/$file" \
       "$PAYLOAD/packaging/linux/"
done

chmod +x "$PAYLOAD/packaging/linux/install.sh"

printf 'engine_version=%s\nengine_commit=%s\ndesktop_commit=%s\n' \
    "$ROMM_ENGINE_TAG" \
    "$ENGINE_REV" \
    "$DESKTOP_REV" \
    > "$PAYLOAD/source-revisions.txt"

echo "Generating self-extracting installer..."

makeself \
    --gzip \
    --sha256 \
    "$PAYLOAD" \
    "$WORK/installer.run" \
    "RomM-On-Demand Desktop for Linux" \
    ./packaging/linux/install.sh

chmod +x "$WORK/installer.run"

mv "$WORK/installer.run" "$OUTPUT"

(
    cd "$OUTPUT_DIR"
    sha256sum "$(basename "$OUTPUT")" \
        > "$(basename "$OUTPUT").sha256"
)

echo
echo "Installer generated:"
echo "$OUTPUT"
echo
cat "$OUTPUT.sha256"
