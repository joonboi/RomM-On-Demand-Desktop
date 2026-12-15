#!/usr/bin/env bash
set -euo pipefail
# Linux test fixtures only; never publish these as releases.
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
out="${1:-$root/artifacts/engine-version-fixtures}"
mkdir -p "$out"
out="$(cd "$out" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
git clone --quiet https://github.com/joonboi/RomM-On-Demand.git "$work/source"
git -C "$work/source" checkout --quiet --detach c30a94c56395ef5f2158de9e69d92f4737288030
for version in 0.9.0 1.0.0 1.2.3; do
    prefix="$out/$version"
    if [[ -e "$prefix" ]]; then
        echo "Refusing to overwrite existing fixture: $prefix" >&2
        exit 1
    fi
done
# Keep ABI and SONAME unchanged; only the reported version varies.
for version in 0.9.0 1.0.0 1.2.3; do
    git -C "$work/source" restore src/version.cpp
    sed -i "s/return \"1\.0\.0\";/return \"$version\";/" "$work/source/src/version.cpp"
    grep -F "return \"$version\";" "$work/source/src/version.cpp"
    cmake -S "$work/source" -B "$work/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DCMAKE_INSTALL_PREFIX="$out/$version"
    cmake --build "$work/build" --parallel "${JOBS:-4}"
    cmake --install "$work/build"
    python3 - "$out/$version" "$version" <<'PY'
import ctypes, pathlib, sys
root, expected = pathlib.Path(sys.argv[1]), sys.argv[2]
paths = list(root.rglob("libromm.so.1"))
assert len(paths) == 1, paths
lib = ctypes.CDLL(str(paths[0]))
lib.romm_version_string.restype = ctypes.c_char_p
lib.romm_abi_version.restype = ctypes.c_uint32
assert lib.romm_version_string().decode() == expected
assert lib.romm_abi_version() == 1
print("Verified", expected, paths[0])
PY
done
