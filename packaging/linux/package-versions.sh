#!/usr/bin/env bash

# Package discovery only. These functions never install or remove packages.

package_installed_version() {
    local package="$1"

    case "$FAMILY" in
        debian)
            dpkg-query -W \
                -f='${db:Status-Abbrev}|${Version}\n' \
                "$package" 2>/dev/null |
                awk -F'|' '$1 ~ /^ii/ {print $2}' || true
            ;;
        fedora)
            rpm -q --quiet "$package" || return 0
            rpm -q --qf '%{VERSION}\n' \
                "$package" 2>/dev/null |
                sort -Vu | head -n 1 || true
            ;;
        arch)
            pacman -Q "$package" 2>/dev/null |
                awk '{print $2}' || true
            ;;
    esac
}

package_available_version() {
    local package="$1"

    case "$FAMILY" in
        debian)
            LC_ALL=C apt-cache policy "$package" |
                awk '$1 == "Candidate:" && $2 != "(none)" {
                    print $2
                }'
            ;;
        fedora)
            LC_ALL=C dnf -q repoquery \
                --available \
                --latest-limit=1 \
                --queryformat '%{version}' \
                "$package" |
                sort -Vu | tail -n 1
            ;;
        arch)
            LC_ALL=C pacman -Si "$package" |
                awk -F' *: *' '$1 ~ /^Version *$/ {
                    print $2
                    exit
                }'
            ;;
    esac
}

package_upstream_version() {
    local version="$1"

    # Remove the distribution epoch.
    version="${version#*:}"

    # Debian repackaged or reverted upstream versions.
    # The +really suffix identifies the actual upstream version.
    if [[ "$FAMILY" == debian && "$version" == *+really* ]]; then
        version="${version##*+really}"
    fi

    # Obtain the upstream numeric version for minimum
    # compatibility comparisons.
    if [[ "$version" =~ ^([0-9]+(\.[0-9]+)*) ]]; then
        printf '%s\n' "${BASH_REMATCH[1]}"
    else
        return 1
    fi
}

package_meets_minimum() {
    local version="$1"
    local minimum="$2"
    local upstream

    [[ -n "$version" ]] || return 1
    [[ -n "$minimum" ]] || return 0

    upstream="$(package_upstream_version "$version")" ||
        return 1

    version_at_least "$upstream" "$minimum"
}

package_decision() {
    local package="$1"
    local minimum="${2:-}"
    local installed available action

    installed="$(package_installed_version "$package")"

    if package_meets_minimum "$installed" "$minimum"; then
        printf '%s|%s|%s|%s|KEEP\n' \
            "$package" "$minimum" "$installed" ""
        return 0
    fi

    available="$(package_available_version "$package")" ||
        return 1

    if ! package_meets_minimum "$available" "$minimum"; then
        action=UNAVAILABLE
    elif [[ -n "$installed" ]]; then
        action=UPGRADE
    else
        action=INSTALL
    fi

    printf '%s|%s|%s|%s|%s\n' \
        "$package" "$minimum" "$installed" \
        "$available" "$action"

    [[ "$action" != UNAVAILABLE ]]
}
