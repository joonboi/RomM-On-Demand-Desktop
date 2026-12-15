#!/usr/bin/env bash

declare -a PLAN_INSTALL=()
declare -a PLAN_UPGRADE=()
declare -a PLAN_KEEP=()
declare -a PLAN_UNAVAILABLE=()

declare -A PACKAGE_MINIMUM=()

load_package_minimums() {
    local entry package minimum
    local -a entries=()

    source "$ROOT/packaging/common/linux-minimums.conf"

    case "$FAMILY" in
        debian) entries=("${DEBIAN_MINIMUMS[@]}");;
        fedora) entries=("${FEDORA_MINIMUMS[@]}");;
        arch)   entries=("${ARCH_MINIMUMS[@]}");;
        *) return 1;;
    esac

    PACKAGE_MINIMUM=()

    for entry in "${entries[@]}"; do
        IFS='|' read -r package minimum <<< "$entry"
        PACKAGE_MINIMUM["$package"]="$minimum"
    done
}

create_package_plan() {
    local package minimum installed available action result
    local -a packages=()
    local -A seen=()

    PLAN_INSTALL=()
    PLAN_UPGRADE=()
    PLAN_KEEP=()
    PLAN_UNAVAILABLE=()

    RUNTIME=("${BASE_RUNTIME[@]}")
    load_package_minimums
    configure_qt_runtime || return 1

    for package in "${BUILD[@]}" "${RUNTIME[@]}"; do
        [[ -n "$package" ]] || continue

        if [[ -z "${seen[$package]:-}" ]]; then
            packages+=("$package")
            seen["$package"]=1
        fi
    done

    printf '\nChecking distribution packages...\n\n'

    printf '%-27s %-12s %-25s %-25s %s\n' \
        Package Minimum Installed Available Action

    for package in "${packages[@]}"; do
        minimum="${PACKAGE_MINIMUM[$package]:-}"

        if ! result="$(package_decision "$package" "$minimum")"; then
            if [[ -z "$result" ]]; then
                result="$package|$minimum|||UNAVAILABLE"
            fi
        fi

        IFS='|' read -r \
            package minimum installed available action <<< "$result"

        printf '%-27s %-12s %-25s %-25s %s\n' \
            "$package" "${minimum:--}" "${installed:--}" \
            "${available:--}" "$action"

        case "$action" in
            KEEP)
                PLAN_KEEP+=("$package")
                ;;
            INSTALL)
                PLAN_INSTALL+=("$package")
                ;;
            UPGRADE)
                PLAN_UPGRADE+=("$package")
                ;;
            *)
                PLAN_UNAVAILABLE+=("$package")
                ;;
        esac
    done

    printf '\nPackage transaction summary:\n'
    printf '  Keep:        %s\n' "${#PLAN_KEEP[@]}"
    printf '  Install:     %s\n' "${#PLAN_INSTALL[@]}"
    printf '  Upgrade:     %s\n' "${#PLAN_UPGRADE[@]}"
    printf '  Unavailable: %s\n' "${#PLAN_UNAVAILABLE[@]}"

    if ((${#PLAN_UNAVAILABLE[@]})); then
        printf '\nNo compatible package candidate found for:\n'
        printf '  %s\n' "${PLAN_UNAVAILABLE[@]}"
        return 1
    fi
}

approve_package_plan() {
    local answer

    if ((${#PLAN_UNAVAILABLE[@]})); then
        return 1
    fi

    if ((${#PLAN_INSTALL[@]} == 0 &&
         ${#PLAN_UPGRADE[@]} == 0)); then
        echo "All required packages are compatible."
        return 0
    fi

    if ((${#PLAN_INSTALL[@]})); then
        printf '\nPackages to install:\n'
        printf '  %s\n' "${PLAN_INSTALL[@]}"
    fi

    if ((${#PLAN_UPGRADE[@]})); then
        printf '\nPackages requiring upgrades:\n'
        printf '  %s\n' "${PLAN_UPGRADE[@]}"
    fi

    printf '\nSystem package changes require your approval.\n'
    printf 'Continue? [y/N]: '

    read -r answer

    case "$answer" in
        y|Y|yes|YES|Yes) return 0;;
        *)
            echo "Installation cancelled."
            return 1
            ;;
    esac
}

configure_qt_runtime() {
    local base_package wayland_package version

    case "$FAMILY" in
        debian)
            base_package=qt6-base-dev
            wayland_package=qt6-wayland
            ;;
        fedora)
            base_package=qt6-qtbase
            wayland_package=qt6-qtwayland
            ;;
        arch)
            base_package=qt6-base
            wayland_package=qt6-wayland
            ;;
        *)
            return 1
            ;;
    esac

    version="$(package_installed_version "$base_package")"

    if [[ -z "$version" ]] ||
       ! package_meets_minimum "$version" "$QT_MIN"; then
        version="$(package_available_version "$base_package")"
    fi

    [[ -n "$version" ]] || return 1

    if ! package_meets_minimum "$version" "6.10.0"; then
        RUNTIME+=("$wayland_package")
        PACKAGE_MINIMUM["$wayland_package"]="$QT_MIN"
    fi
}
