#!/usr/bin/env bash

set -Eeuo pipefail
export LC_ALL=C

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

source "$ROOT/packaging/common/dependencies.conf"

version_at_least() {
    local installed="$1"
    local minimum="$2"

    [[ -n "$installed" ]] || return 1

    [[ "$(printf '%s\n' "$minimum" "$installed" |
        sort -V | head -n 1)" == "$minimum" ]]
}

module_version() {
    command -v pkg-config >/dev/null 2>&1 || return 0
    pkg-config --modversion "$1" 2>/dev/null || true
}

dependency_version() {
    case "$1" in
        cmake)
            cmake --version 2>/dev/null |
                awk 'NR == 1 {print $3}' || true
            ;;
        pkg-config)
            pkg-config --version 2>/dev/null || true
            ;;
        curl)
            module_version libcurl
            ;;
        sqlite)
            module_version sqlite3
            ;;
        openssl)
            module_version openssl
            ;;
        json)
            module_version nlohmann_json
            ;;
        zlib)
            module_version zlib
            ;;
        fuse3)
            module_version fuse3
            ;;
        qt-core)
            module_version Qt6Core
            ;;
        qt-widgets)
            module_version Qt6Widgets
            ;;
        qt-svg)
            module_version Qt6Svg
            ;;
        qt-concurrent)
            module_version Qt6Concurrent
            ;;
        *)
            return 2
            ;;
    esac
}

DEPENDENCIES=(
    "cmake|CMake|$CMAKE_MIN"
    "pkg-config|pkg-config|$LINUX_PKG_CONFIG_MIN"
    "curl|libcurl|$CURL_MIN"
    "sqlite|SQLite|$SQLITE_MIN"
    "openssl|OpenSSL|$OPENSSL_MIN"
    "json|nlohmann-json|$NLOHMANN_JSON_MIN"
    "zlib|zlib|$ZLIB_MIN"
    "fuse3|FUSE3|$LINUX_FUSE3_MIN"
    "qt-core|Qt6Core|$QT_MIN"
    "qt-widgets|Qt6Widgets|$QT_MIN"
    "qt-svg|Qt6Svg|$QT_MIN"
    "qt-concurrent|Qt6Concurrent|$QT_MIN"
)

dependency_status() {
    local installed="$1"
    local minimum="$2"

    if [[ -z "$installed" ]]; then
        printf 'MISSING\n'
    elif version_at_least "$installed" "$minimum"; then
        printf 'COMPATIBLE\n'
    else
        printf 'OUTDATED\n'
    fi
}

compiler_supports() {
    local compiler="$1"
    local standard="$2"
    local language="$3"

    command -v "$compiler" >/dev/null 2>&1 || return 1

    printf 'int main(void) { return 0; }\n' |
        "$compiler" \
            "-std=$standard" \
            -x "$language" \
            -fsyntax-only - \
            >/dev/null 2>&1
}

dependency_report() {
    local mode="${1:-human}"
    local entry key name minimum installed status
    local failed=0

    if [[ "$mode" == human ]]; then
        printf '%-22s %-12s %-12s %s\n' \
            Dependency Minimum Installed Status
    fi

    for entry in "${DEPENDENCIES[@]}"; do
        IFS='|' read -r key name minimum <<< "$entry"

        installed="$(dependency_version "$key")"
        status="$(dependency_status "$installed" "$minimum")"

        if [[ "$mode" == machine ]]; then
            printf '%s|%s|%s|%s\n' \
                "$key" "$minimum" "$installed" "$status"
        else
            printf '%-22s %-12s %-12s %s\n' \
                "$name" "$minimum" "${installed:--}" "$status"
        fi

        [[ "$status" == COMPATIBLE ]] || failed=1
    done

    for entry in 'cc|c99|c' 'c++|c++17|c++'; do
        IFS='|' read -r key minimum name <<< "$entry"

        if compiler_supports "$key" "$minimum" "$name"; then
            status=COMPATIBLE
        elif command -v "$key" >/dev/null 2>&1; then
            status=OUTDATED
            failed=1
        else
            status=MISSING
            failed=1
        fi

        if [[ "$mode" == machine ]]; then
            printf '%s|%s||%s\n' "$key" "$minimum" "$status"
        else
            printf '%-22s %-12s %s\n' \
                "$key" "$minimum" "$status"
        fi
    done

    for key in make fusermount3; do
        if command -v "$key" >/dev/null 2>&1; then
            status=COMPATIBLE
        else
            status=MISSING
            failed=1
        fi

        if [[ "$mode" == machine ]]; then
            printf '%s|||%s\n' "$key" "$status"
        else
            printf '%-22s %s\n' "$key" "$status"
        fi
    done

    return "$failed"
}

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    case "${1:-}" in
        --machine)
            dependency_report machine
            ;;
        *)
            dependency_report human
            ;;
    esac
fi
