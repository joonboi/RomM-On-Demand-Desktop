#!/usr/bin/env python3
"""Serve existing engine fixtures without rebuilding or publishing releases."""
import argparse
import hashlib
import http.server
import json
import pathlib
import platform
import re
import tempfile
import shutil
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
targets = {
    "linux-amd64": ("libromm.so.1", "romm-on-demand-desktop"),
    "linux-arm64": ("libromm.so.1", "romm-on-demand-desktop"),
    "windows-amd64": ("romm.dll", "romm-on-demand-desktop.exe"),
    "windows-arm64": ("romm.dll", "romm-on-demand-desktop.exe"),
    "macos-universal2": ("libromm.1.dylib", "romm-on-demand-desktop"),
}
arch = {"x86_64": "amd64", "amd64": "amd64", "aarch64": "arm64", "arm64": "arm64"}.get(platform.machine().lower())
system = {"Linux": "linux", "Windows": "windows", "Darwin": "macos"}.get(platform.system())
native = "macos-universal2" if system == "macos" else f"{system}-{arch}"
parser.add_argument("--platform", choices=targets, default=native)
parser.add_argument("--engine", default="1.2.3")
parser.add_argument("--engine-file", type=pathlib.Path,
                    help="Existing native engine fixture; required outside Linux AMD64")
parser.add_argument("--desktop", default="1.0.0")
parser.add_argument("--desktop-file", type=pathlib.Path,
                    help="Existing development desktop executable to serve")
parser.add_argument("--minimum-engine", default="1.0.0")
parser.add_argument("--port", type=int, default=8766)
parser.add_argument("--corrupt", action="store_true")
parser.add_argument("--wrong-runtime-version", action="store_true")
args = parser.parse_args()
if args.platform not in targets:
    parser.error("Choose a supported --platform")
for version in (args.engine, args.desktop, args.minimum_engine):
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        parser.error("Expected a stable three-part fixture version")
if not 1 <= args.port <= 65535:
    parser.error("Choose a valid local port")
root = pathlib.Path(__file__).resolve().parents[1]
engine_name, desktop_name = targets[args.platform]
if args.engine_file is None and args.platform != "linux-amd64":
    parser.error("Supply --engine-file with the existing native fixture")
source = args.engine_file or root / "artifacts/engine-version-fixtures" / args.engine / "lib/libromm.so.1"
if not source.is_file():
    parser.error(f"Missing fixture: {source}")
with tempfile.TemporaryDirectory(prefix="romm-update-test-") as temp:
    directory = pathlib.Path(temp)
    name = engine_name
    package = directory / name
    shutil.copyfile(source, package)
    digest = hashlib.sha256(package.read_bytes()).hexdigest()
    base = f"http://127.0.0.1:{args.port}"
    manifest = {"schema": 1, "engine": {"version": "9.9.9" if args.wrong_runtime_version else args.engine, "abi": 1,
        "packages": {args.platform: {"url": base + "/" + name,
        "sha256": digest, "size": package.stat().st_size}}},
        "desktop": {"version": args.desktop, "minimum_engine": args.minimum_engine}}
    if args.desktop_file:
        if not args.desktop_file.is_file():
            parser.error(f"Missing desktop fixture: {args.desktop_file}")
        desktop_package = directory / desktop_name
        shutil.copyfile(args.desktop_file, desktop_package)
        manifest["desktop"]["packages"] = {args.platform: {
            "url": base + "/" + desktop_name,
            "sha256": hashlib.sha256(desktop_package.read_bytes()).hexdigest(),
            "size": desktop_package.stat().st_size}}
    (directory / "manifest.json").write_text(json.dumps(manifest))
    # Ephemeral development signing key; never used for production.
    private = directory / "test-private.pem"
    public = directory / "test-public.der"
    subprocess.run(["openssl", "genpkey", "-algorithm", "ED25519", "-out", str(private)], check=True)
    subprocess.run(["openssl", "pkey", "-in", str(private), "-pubout", "-outform", "DER", "-out", str(public)], check=True)
    subprocess.run(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", str(private),
        "-in", str(directory / "manifest.json"), "-out", str(directory / "manifest.sig")], check=True)
    private.unlink()
    (directory / "test-public.raw").write_bytes(public.read_bytes()[-32:])
    public.unlink()
    print("Development public key:", (directory / "test-public.raw").read_bytes().hex(), flush=True)
    for component, version in (("engine", args.engine), ("desktop", args.desktop)):
        (directory / (component + ".json")).write_text(json.dumps({
            "tag_name": "v" + version, "draft": False, "prerelease": False}))
    if args.corrupt:
        with package.open("ab") as stream:
            stream.write(b"corrupt")
    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **kw):
            super().__init__(*a, directory=temp, **kw)
    print(f"Serving {args.platform} native fixtures on loopback", flush=True)
    print(f"ROMM_TEST_UPDATE_PUBLIC_KEY_HEX={(directory / 'test-public.raw').read_bytes().hex()}", flush=True)
    print(f"ROMM_TEST_ENGINE_RELEASE_URL={base}/engine.json", flush=True)
    print(f"ROMM_TEST_DESKTOP_RELEASE_URL={base}/desktop.json", flush=True)
    print(f"ROMM_TEST_MANIFEST_URL={base}/manifest.json", flush=True)
    with http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler) as server:
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
