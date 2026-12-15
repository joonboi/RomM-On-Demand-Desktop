#!/usr/bin/env bash

package_owner() {
    local path="$1"

    case "$FAMILY" in
        debian)
            dpkg-query -S "$path" 2>/dev/null |
                awk -F': ' '{print $1}' |
                cut -d: -f1 || true
            ;;
        fedora)
            rpm -qf --qf '%{NAME}\n' "$path" \
                2>/dev/null || true
            ;;
        arch)
            pacman -Qoq "$path" 2>/dev/null || true
            ;;
    esac
}

protect_file_owner() {
    local path="$1"

    package_owner "$path"

    if [[ -e "$path" ]]; then
        package_owner "$(readlink -f "$path")"
    fi
}

protect_linked_libraries() {
    local binary="$1"
    local path

    while IFS= read -r path; do
        protect_file_owner "$path"
    done < <(
        ldd "$binary" 2>/dev/null |
            awk '{
                for (i = 1; i <= NF; i++) {
                    if ($i ~ /^\//) print $i
                }
            }'
    )
}

find_qt_plugins() {
    local tool directory

    if [[ -n "${QT_RUNTIME_PLUGINS:-}" &&
          -d "$QT_RUNTIME_PLUGINS/platforms" ]]; then
        printf '%s\n' "$QT_RUNTIME_PLUGINS"
        return 0
    fi

    for tool in \
        qtpaths6 \
        qtpaths-qt6 \
        /usr/lib/qt6/bin/qtpaths \
        /usr/lib64/qt6/bin/qtpaths \
        qmake6
    do
        command -v "$tool" >/dev/null 2>&1 || continue

        directory="$("$tool" --query QT_INSTALL_PLUGINS \
            2>/dev/null || true)"

        if [[ ! -d "$directory" ]]; then
            directory="$("$tool" -query QT_INSTALL_PLUGINS \
                2>/dev/null || true)"
        fi

        if [[ -d "$directory/platforms" ]]; then
            printf '%s\n' "$directory"
            return 0
        fi
    done

    return 1
}

collect_runtime_packages() {
    local binary="$1"
    local plugins plugin

    plugins="$(find_qt_plugins)" || {
        echo "Unable to locate Qt6 runtime plugins." >&2
        return 1
    }

    {
        printf '%s\n' "${RUNTIME[@]}"

        protect_linked_libraries "$binary"

        protect_file_owner "$(command -v fusermount3)"

        while IFS= read -r -d '' plugin; do
            protect_file_owner "$plugin"
            protect_linked_libraries "$plugin"
        done < <(
            find "$plugins" -type f -name '*.so' -print0
        )
    } | sort -u > "$WORK/runtime-packages"

    [[ -s "$WORK/runtime-packages" ]]
}

verify_runtime() {
    local binary="$1"
    local output plugins

    output="$(ldd "$binary")" || return 1

    if grep -q 'not found' <<< "$output"; then
        printf '%s\n' "$output"
        return 1
    fi

    command -v fusermount3 >/dev/null || return 1

    [[ -c /dev/fuse ]] || {
        echo "FUSE device is unavailable."
        return 1
    }

    plugins="$(find_qt_plugins)" || return 1

    if [[ ! -f "$plugins/platforms/libqxcb.so" ]]; then
        echo "Qt X11 platform plugin is missing."
        return 1
    fi

    if ! compgen -G "$plugins/platforms/libqwayland*.so" >/dev/null; then
        echo "Qt Wayland platform plugin is missing."
        return 1
    fi

    local plugin

    for plugin in \
        "$plugins/platforms/libqxcb.so" \
        "$plugins"/platforms/libqwayland*.so
    do
        [[ -f "$plugin" ]] || continue

        output="$(ldd "$plugin")" || return 1

        if grep -q 'not found' <<< "$output"; then
            echo "Missing runtime dependencies for $plugin"
            printf '%s\n' "$output"
            return 1
        fi
    done

    return 0
}

cleanup_debian_package() {
    local package="$1"

    apt-get -s \
        -o APT::Get::AutomaticRemove=false \
        remove "$package" \
        > "$WORK/removal-plan" 2>&1 || return 1

    awk '/^Remv / {print $2}' "$WORK/removal-plan" |
        cut -d: -f1 |
        sort -u > "$WORK/proposed-removal"

    [[ "$(cat "$WORK/proposed-removal")" == "$package" ]] ||
        return 1

    if grep -Eq '^(Inst|Conf) ' "$WORK/removal-plan"; then
        return 1
    fi

    sudo apt-get \
        -o APT::Get::AutomaticRemove=false \
        remove -y "$package"
}

cleanup_fedora_package() {
    local package="$1"

    sudo rpm -e --test "$package" \
        > "$WORK/removal-plan" 2>&1 || return 1

    sudo rpm -e "$package"
}

cleanup_arch_package() {
    local package="$1"
    local proposed

    proposed="$(pacman -R --print \
        --print-format '%n' "$package" 2>/dev/null)" ||
        return 1

    [[ "$proposed" == "$package" ]] || return 1

    sudo pacman -R --noconfirm "$package"
}

cleanup_packages() {
    local binary="$1"
    local package
    local changed=1

    snapshot > "$WORK/after-build"

    comm -13 "$WORK/before" "$WORK/after-build" \
        > "$WORK/added-packages"

    [[ -s "$WORK/added-packages" ]] || return 0

    collect_runtime_packages "$binary" || {
        echo "Cleanup skipped: runtime inventory unavailable."
        return 0
    }

    protect_new_runtime_packages || return 1

    comm -23 \
        "$WORK/build-packages-added" \
        "$WORK/runtime-packages" \
        > "$WORK/cleanup-candidates"

    printf '\nRemoving temporary build dependencies...\n'

    while (( changed )); do
        changed=0

        while IFS= read -r package; do
            [[ -n "$package" ]] || continue

            snapshot > "$WORK/current-packages"

            grep -Fxq "$package" "$WORK/current-packages" ||
                continue

            case "$FAMILY" in
                debian)
                    cleanup_debian_package "$package" ||
                        continue
                    ;;
                fedora)
                    cleanup_fedora_package "$package" ||
                        continue
                    ;;
                arch)
                    cleanup_arch_package "$package" ||
                        continue
                    ;;
            esac

            snapshot > "$WORK/current-packages"
            if ! grep -Fxq "$package" "$WORK/current-packages"; then
                changed=1
            fi

        done < "$WORK/cleanup-candidates"
    done

    snapshot > "$WORK/after-cleanup"

    comm -23 "$WORK/after-build" "$WORK/after-cleanup" \
        > "$WORK/removed-packages"

    printf '\nTemporary packages removed:\n'
    cat "$WORK/removed-packages"

    comm -12 "$WORK/cleanup-candidates" "$WORK/after-cleanup" > "$WORK/retained-build-packages"
    if [[ -s "$WORK/retained-build-packages" ]]; then
        echo "Packages retained because safe removal was not possible:"
        cat "$WORK/retained-build-packages"
    fi
    verify_runtime "$binary"
}
