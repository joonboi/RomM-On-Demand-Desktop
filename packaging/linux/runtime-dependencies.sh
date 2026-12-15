#!/usr/bin/env bash
set -euo pipefail

minimum=$1
target=$2
. /etc/os-release
case " ${ID:-} ${ID_LIKE:-} " in
    *' debian '*|*' ubuntu '*|*' raspbian '*) manager=apt-get ;;
    *' fedora '*) manager=dnf ;;
    *' arch '*|*' cachyos '*) manager=pacman ;;
    *) echo "Unsupported Linux package manager for ${PRETTY_NAME:-this system}." >&2; exit 1 ;;
esac

fuse_supported() {
    local version
    version=$(fusermount3 --version 2>/dev/null | sed -nE 's/.* ([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' | head -n1) || return 1
    [[ -n "$version" && "$(printf '%s\n' "$minimum" "$version" | sort -V | head -n1)" == "$minimum" ]]
}

missing_libraries() {
    local binary dependencies
    shopt -s nullglob
    for binary in "$target"/bin/romm-on-demand-desktop "$target"/lib/*.so.* "$target"/plugins/*/*.so; do
        dependencies=$(env -u LD_PRELOAD -u LD_LIBRARY_PATH ldd "$binary") || return 1
        awk '$2 == "=>" && $3 == "not" && $4 == "found" { print $1 }' <<< "$dependencies"
    done
}

debian_package() {
    case "$1" in
        libGL.so.1) echo libgl1 ;;
        libEGL.so.1) echo libegl1 ;;
        libGLX.so.0) echo libglx0 ;;
        libOpenGL.so.0) echo libopengl0 ;;
        libdbus-1.so.3) echo libdbus-1-3 ;;
        libexpat.so.1) echo libexpat1 ;;
        libfontconfig.so.1) echo libfontconfig1 ;;
        libfreetype.so.6) echo libfreetype6 ;;
        libglib-2.0.so.0|libgthread-2.0.so.0|libgobject-2.0.so.0) echo libglib2.0-0t64 ;;
        libgssapi_krb5.so.2) echo libgssapi-krb5-2 ;;
        libICE.so.6) echo libice6 ;;
        libSM.so.6) echo libsm6 ;;
        libX11.so.6) echo libx11-6 ;;
        libXau.so.6) echo libxau6 ;;
        libXdmcp.so.6) echo libxdmcp6 ;;
        libXext.so.6) echo libxext6 ;;
        libXrender.so.1) echo libxrender1 ;;
        libzstd.so.1) echo libzstd1 ;;
        *) echo "No APT provider is configured for required library $1." >&2; return 1 ;;
    esac
}

missing=$(missing_libraries | sort -u)
packages=()
tray_uuid=""
tray_required=false
find_tray_extension() {
    local uuid available
    available=$(gnome-extensions list 2>/dev/null) || return 1
    for uuid in ubuntu-appindicators@ubuntu.com appindicatorsupport@rgcjonas.gmail.com; do
        if grep -Fxq "$uuid" <<< "$available"; then
            tray_uuid=$uuid
            return 0
        fi
    done
    return 1
}
find_installed_tray_extension() {
    local uuid directory
    for uuid in ubuntu-appindicators@ubuntu.com appindicatorsupport@rgcjonas.gmail.com; do
        for directory in "${XDG_DATA_HOME:-$HOME/.local/share}" /usr/local/share /usr/share; do
            if [[ -f "$directory/gnome-shell/extensions/$uuid/metadata.json" ]]; then
                tray_uuid=$uuid
                return 0
            fi
        done
    done
    return 1
}
case "${XDG_CURRENT_DESKTOP:-}" in
    *GNOME*|*gnome*|*Ubuntu*|*ubuntu*)
        tray_required=true
        command -v gnome-extensions >/dev/null || { echo "GNOME extension management is unavailable." >&2; exit 1; }
        if ! find_tray_extension && ! find_installed_tray_extension; then
            case "$manager" in
                apt-get|dnf|pacman) packages+=(gnome-shell-extension-appindicator) ;;
            esac
        fi
        ;;
esac
if ! fuse_supported; then
    case "$manager" in
        apt-get)
            version=$(LC_ALL=C apt-cache policy fuse3 | awk '/Candidate:/ {print $2}')
            if [[ -z "$version" ]] || ! dpkg --compare-versions "${version#*:}" ge "$minimum"; then
                echo "APT candidate for fuse3 is ${version:-unavailable}. Version $minimum or newer is required." >&2
                exit 1
            fi
            packages+=(fuse3)
            ;;
        dnf) packages+=("fuse3 >= $minimum") ;;
        pacman)
            pacman -Q fuse3 >&2 || true
            echo "FUSE $minimum or newer is required. Installing against unverified Arch package databases could cause a partial upgrade." >&2
            exit 1
            ;;
    esac
fi

while IFS= read -r name; do
    [[ -n "$name" ]] || continue
    case "$manager" in
        apt-get) package=$(debian_package "$name"); packages+=("$package") ;;
        dnf) packages+=("$name()(64bit)") ;;
        pacman)
            echo "Missing required host libraries: $missing. Installing against unverified Arch package databases could cause a partial upgrade." >&2
            exit 1
            ;;
    esac
done <<< "$missing"

if (("${#packages[@]}")); then
    test -x /usr/bin/pkexec || { echo 'PolicyKit is required to authorize installation of system dependencies.' >&2; exit 1; }
    case "$manager" in
        apt-get) /usr/bin/pkexec /usr/bin/apt-get install -y --no-install-recommends "${packages[@]}" ;;
        dnf) /usr/bin/pkexec /usr/bin/dnf install -y "${packages[@]}" ;;
        pacman)
            # Use existing sync databases; never refresh them independently.
            /usr/bin/pkexec /usr/bin/pacman -S --needed --noconfirm "${packages[@]}"
            ;;
    esac
fi

fuse_supported || { echo "The required fusermount3 version ($minimum or newer) is unavailable." >&2; exit 1; }
missing=$(missing_libraries | sort -u)
if [[ -n "$missing" ]]; then
    echo "Required host libraries are unavailable: $missing" >&2
    exit 1
fi

if "$tray_required"; then
    rm -f -- "$target/installer/session-restart-required.txt"
    if ! find_tray_extension; then
        find_installed_tray_extension || { echo "AppIndicator extension files are unavailable." >&2; exit 1; }
        touch "$target/installer/session-restart-required.txt"
    fi
    # GVariant array of strings: preserve existing entries and append only our UUID.
    enabled=$(gsettings get org.gnome.shell enabled-extensions)
    if [[ "$enabled" != *"'$tray_uuid'"* ]]; then
        case "$enabled" in
            '@as []'|'[]') updated="['$tray_uuid']" ;;
            '['*']') updated="${enabled%]}, '$tray_uuid']" ;;
            *) echo "Unexpected GNOME enabled-extensions value." >&2; exit 1 ;;
        esac
        gsettings set org.gnome.shell enabled-extensions "$updated"
    fi
    if [[ $(gsettings get org.gnome.shell disable-user-extensions) == true ]]; then
        echo "GNOME extensions are globally disabled. Enable extensions in GNOME Extensions before launching RomM." >&2
        touch "$target/installer/session-restart-required.txt"
    fi
fi
