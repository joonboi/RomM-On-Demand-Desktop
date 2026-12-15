#!/usr/bin/env bash
# Stage the native Linux build without inheriting paths from the build host.
set -euo pipefail

out=$(realpath -m "$1")
qt=$(realpath "$QT_ROOT_DIR")
fuse=$(realpath "${ROMM_FUSE_PREFIX:?Set ROMM_FUSE_PREFIX to the validated FUSE SDK}")
mkdir -p "$out"/{bin,lib,plugins,licenses/libfuse}
install -m755 build/romm-on-demand-desktop "$out/bin/"
if [[ -n ${ROMM_SHARED_ENGINE_RUNTIME:-} ]]; then
    install -m755 build/romm-engine-maintenance "$out/bin/"
    install -m644 "$ROMM_SHARED_ENGINE_RUNTIME/libromm.so.1" "$out/lib/libromm.so.1"
fi
cp "$fuse"/licenses/* "$out/licenses/libfuse/"

# Preserve SONAMEs as real files so the payload can survive archive transport.
for library in "$qt"/lib/libQt6*.so.6 "$qt"/lib/libicu*.so.[0-9]* "$fuse"/lib/libfuse3.so.[0-9]*; do
    [[ -f "$library" ]] || continue
    soname=$(patchelf --print-soname "$library")
    [[ -n "$soname" ]]
    cp -L "$library" "$out/lib/$soname"
done

# The application uses Widgets, SVG and Concurrent. SQL drivers and desktop
# theme extensions can add unrelated dependencies to the package.
for plugin in platforms/libqxcb.so platforms/libqoffscreen.so imageformats/libqsvg.so iconengines/libqsvgicon.so tls/libqopensslbackend.so; do
    install -Dm755 "$qt/plugins/$plugin" "$out/plugins/$plugin"
done

# Retain only the Qt libraries reachable from the executable and plugins.
declare -A required=()
require_libraries() {
    local binary=$1 name
    while IFS= read -r name; do
        [[ -f "$out/lib/$name" && ! ${required[$name]+present} ]] || continue
        required[$name]=1
        require_libraries "$out/lib/$name"
    done < <(patchelf --print-needed "$binary")
}
require_libraries "$out/bin/romm-on-demand-desktop"
if [[ -n ${ROMM_SHARED_ENGINE_RUNTIME:-} ]]; then
    required[libromm.so.1]=1
    require_libraries "$out/lib/libromm.so.1"
    require_libraries "$out/bin/romm-engine-maintenance"
fi
for plugin in "$out"/plugins/*/*.so; do
    require_libraries "$plugin"
    patchelf --set-rpath '$ORIGIN/../../lib' "$plugin"
done
for library in "$out"/lib/*; do
    name=${library##*/}
    if [[ ${required[$name]+present} ]]; then
        patchelf --set-rpath '$ORIGIN' "$library"
    else
        unlink "$library"
    fi
done
bash packaging/linux/stage-x11-libraries.sh "$out/lib" "$out/licenses/x11"
patchelf --set-rpath '$ORIGIN/../lib' "$out/bin/romm-on-demand-desktop"
if [[ -n ${ROMM_SHARED_ENGINE_RUNTIME:-} ]]; then
    patchelf --set-rpath '$ORIGIN/../lib' "$out/bin/romm-engine-maintenance"
    env -u LD_LIBRARY_PATH -u LD_PRELOAD "$out/bin/romm-engine-maintenance" --probe
    env -u LD_LIBRARY_PATH -u LD_PRELOAD "$out/bin/romm-on-demand-desktop" --update-probe
fi

printf '[Paths]\nPrefix=..\nPlugins=plugins\nLibraries=lib\n' > "$out/bin/qt.conf"
install -m644 assets/icons/connected.svg "$out/romm-on-demand-desktop.svg"
install -m644 assets/icons/ATTRIBUTION.md "$out/licenses/artwork.md"
install -m644 packaging/linux/romm-on-demand-desktop.desktop "$out/"
bash packaging/linux/audit-runtime.sh "$out"
