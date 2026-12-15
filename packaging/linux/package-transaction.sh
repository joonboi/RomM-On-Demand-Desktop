#!/usr/bin/env bash

refresh_package_metadata() {
    case "$FAMILY" in
        debian)
            sudo apt-get update
            ;;
        fedora)
            sudo dnf makecache --refresh
            ;;
        arch)
            # Never refresh Arch repositories independently
            # of a complete system upgrade.
            echo "Using the existing synchronized package database."
            ;;
    esac
}

execute_native_transaction() {
    (($#)) || return 0

    case "$FAMILY" in
        debian)
            apt-get -s install --no-remove "$@" || return 1
            sudo apt-get install --no-remove "$@"
            ;;
        fedora)
            sudo dnf install "$@"
            ;;
        arch)
            local planned package version installed

            planned="$(pacman -S --needed --print \
                --print-format '%n %v' "$@")" || return 1

            while read -r package version; do
                [[ -n "$package" ]] || continue

                installed="$(pacman -Q "$package" 2>/dev/null |
                    awk '{print $2}' || true)"

                if [[ -n "$installed" &&
                      "$installed" != "$version" ]]; then
                    printf '%s\n' \
                        "Cannot safely install required dependencies." \
                        "Package: $package" \
                        "Installed: $installed" \
                        "Required transaction: $version" \
                        "No system upgrade will be performed."
                    return 1
                fi
            done <<< "$planned"

            sudo pacman -S --needed "$@"
            ;;
    esac
}

execute_package_plan() {
    local package
    local -a runtime_requested=()
    local -a build_requested=()
    local -A runtime_set=()

    for package in "${RUNTIME[@]}"; do
        runtime_set["$package"]=1
    done

    for package in "${PLAN_INSTALL[@]}" "${PLAN_UPGRADE[@]}"; do
        if [[ -n "${runtime_set[$package]:-}" ]]; then
            runtime_requested+=("$package")
        else
            build_requested+=("$package")
        fi
    done

    printf '\nInstalling required runtime dependencies...\n'

    execute_native_transaction "${runtime_requested[@]}" ||
        return 1

    snapshot > "$WORK/before-build-packages"

    printf '\nInstalling required build dependencies...\n'

    execute_native_transaction "${build_requested[@]}" ||
        return 1

    snapshot > "$WORK/after-build-packages"

    comm -13 \
        "$WORK/before-build-packages" \
        "$WORK/after-build-packages" \
        > "$WORK/build-packages-added"
}

prepare_dependencies() {
    : > "$WORK/build-packages-added"
    local answer

    source "$ROOT/packaging/linux/check-dependencies.sh"
    source "$ROOT/packaging/linux/package-versions.sh"
    source "$ROOT/packaging/linux/package-plan.sh"

    printf '\nChecking existing dependency compatibility...\n'

    if dependency_report human; then
        echo "All build dependency checks passed."
    fi

    if create_package_plan &&
       ((${#PLAN_INSTALL[@]} == 0 &&
         ${#PLAN_UPGRADE[@]} == 0)); then
        echo "No additional distribution packages required."
        dependency_report
        return $?
    fi

    printf '\nRepository metadata may need refreshing.\n'

    read -r -p \
        "Allow package repository refresh? [y/N] " answer

    case "$answer" in
        y|Y|yes|YES|Yes) ;;
        *)
            echo "Installation cancelled."
            return 1
            ;;
    esac

    sudo -v || return 1

    refresh_package_metadata || return 1

    create_package_plan || return 1
    approve_package_plan || return 1

    execute_package_plan || return 1

    printf '\nValidating installed dependency versions...\n'

    dependency_report human || {
        echo "Dependency compatibility validation failed."
        return 1
    }
}
