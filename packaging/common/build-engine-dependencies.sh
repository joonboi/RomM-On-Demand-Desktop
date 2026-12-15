#!/usr/bin/env bash
# Build the engine's private dependencies; shared engine itself is built later.
# The static dependency triplets keep engine-only updates independent of the
# desktop's Qt and other private runtime libraries.
set -euo pipefail
arch=${1:?Architecture required}
: "${TRIPLET:?Set vcpkg target triplet}" "${RUNNER_TEMP:?}" "${GITHUB_WORKSPACE:?}"
read -r -a ports <<< "${ROMM_VCPKG_PACKAGES:-curl[openssl] sqlite3 openssl nlohmann-json zlib}"
for index in "${!ports[@]}"; do ports[$index]="${ports[$index]}:$TRIPLET"; done
git clone --depth 1 https://github.com/microsoft/vcpkg.git "$RUNNER_TEMP/vcpkg"
cd "$RUNNER_TEMP/vcpkg"
if [[ "$RUNNER_OS" == Windows ]]; then
    release=$(sed -n 's/^VCPKG_TOOL_RELEASE_TAG=//p' scripts/vcpkg-tool-metadata.txt | tr -d '\r')
    [[ "$release" =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]]
    tool=vcpkg.exe
    if [[ "$arch" == arm64 ]]; then tool=vcpkg-arm64.exe; fi
    curl -fL --retry 3 --retry-all-errors "https://github.com/microsoft/vcpkg-tool/releases/download/$release/$tool?run=$GITHUB_RUN_ID-$GITHUB_RUN_ATTEMPT" -o vcpkg.exe
    ./vcpkg.exe version --disable-metrics
    export VCPKG_DOWNLOADS="$(cygpath -m "$PWD/downloads")"
    bash "$GITHUB_WORKSPACE/packaging/windows/prefetch-vcpkg-tools.sh" scripts/vcpkg-tools.json "$arch" "$VCPKG_DOWNLOADS"
    ./vcpkg.exe install "${ports[@]}"
else
    ./bootstrap-vcpkg.sh -disableMetrics
    ./vcpkg install "${ports[@]}"
fi
