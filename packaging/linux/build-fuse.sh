#!/usr/bin/env bash
set -euo pipefail
source packaging/common/dependencies.conf

prefix=$1
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

git clone --depth 1 --branch "fuse-$LINUX_FUSE3_MIN" \
    https://github.com/libfuse/libfuse.git "$work/source"
meson setup "$work/build" "$work/source" --prefix "$prefix" --libdir lib --bindir /usr/bin \
    --buildtype release -Dexamples=false -Dtests=false -Dutils=false
meson compile -C "$work/build"
meson install -C "$work/build"
version=$(PKG_CONFIG_PATH="$prefix/lib/pkgconfig" pkg-config --modversion fuse3)
test "$version" = "$LINUX_FUSE3_MIN"
mkdir "$prefix/licenses"
cp "$work/source"/{LICENSE,LGPL2.txt,GPL2.txt} "$prefix/licenses/"
