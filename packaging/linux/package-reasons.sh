#!/usr/bin/env bash

snapshot_manual_packages() {
    case "$FAMILY" in
        debian)
            apt-mark showmanual
            ;;
        fedora)
            dnf -q repoquery --userinstalled \
                --queryformat '%{name}'
            ;;
        arch)
            pacman -Qqe
            ;;
    esac | sort -u
}

mark_runtime_package() {
    local package="$1"

    case "$FAMILY" in
        debian)
            sudo apt-mark manual "$package"
            ;;
        fedora)
            if dnf mark --help 2>&1 |
                grep -qw user
            then
                sudo dnf mark user "$package"
            else
                sudo dnf mark install "$package"
            fi
            ;;
        arch)
            sudo pacman -D --asexplicit "$package"
            ;;
    esac
}

mark_automatic_package() {
    local package="$1"

    case "$FAMILY" in
        debian)
            sudo apt-mark auto "$package"
            ;;
        fedora)
            if dnf mark --help 2>&1 |
                grep -qw dependency
            then
                sudo dnf mark dependency "$package"
            else
                sudo dnf mark remove "$package"
            fi
            ;;
        arch)
            sudo pacman -D --asdeps "$package"
            ;;
    esac
}

protect_new_runtime_packages() {
    local package

    snapshot_manual_packages > "$WORK/manual-current"

    comm -12 \
        "$WORK/added-packages" \
        "$WORK/runtime-packages" \
        > "$WORK/new-runtime-packages"

    while IFS= read -r package; do
        [[ -n "$package" ]] || continue

        if ! grep -Fxq "$package" "$WORK/manual-current"; then
            mark_runtime_package "$package" || return 1
        fi
    done < "$WORK/new-runtime-packages"
}

restore_existing_package_reasons() {
    local package

    snapshot > "$WORK/current-packages"
    snapshot_manual_packages > "$WORK/manual-current"

    comm -12 "$WORK/before" "$WORK/current-packages" \
        > "$WORK/existing-packages"

    while IFS= read -r package; do
        [[ -n "$package" ]] || continue

        if grep -Fxq "$package" "$WORK/manual"; then
            if ! grep -Fxq "$package" "$WORK/manual-current"; then
                mark_runtime_package "$package" || return 1
            fi
        else
            if grep -Fxq "$package" "$WORK/manual-current"; then
                mark_automatic_package "$package" || return 1
            fi
        fi
    done < "$WORK/existing-packages"
}
