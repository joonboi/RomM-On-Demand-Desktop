#!/usr/bin/env python3
"""Exercise maintenance with signed archives and existing native fixtures."""
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import signal

helper, fixture_root = map(Path, sys.argv[1:])
engine_root = fixture_root / "engine-version-fixtures"
desktop_root = fixture_root / "desktop-version-fixtures"
baseline = (engine_root / "1.0.0/lib/libromm.so.1").resolve()
upgrade = (engine_root / "1.2.3/lib/libromm.so.1").resolve()
desktop = desktop_root / "1.0.0/bin/romm-on-demand-desktop"
if not desktop.is_file():
    desktop = desktop_root / "1.0.0/romm-on-demand-desktop"
if not all(path.is_file() for path in (baseline, upgrade, desktop)):
    sys.exit(77)


def identity(path):
    with path.open("rb") as stream:
        return {"sha256": hashlib.file_digest(stream, "sha256").hexdigest(),
                "size": path.stat().st_size}


def run(program, *args, status=0, **kwargs):
    result = subprocess.run([str(program), *map(str, args)], capture_output=True, timeout=40, **kwargs)
    if result.returncode != status:
        raise AssertionError(f"{program.name} {args[0]} returned {result.returncode}: {result.stderr!r}")
    return result.stdout


with tempfile.TemporaryDirectory(prefix="romm-archive-regressions-") as directory:
    base = Path(directory)
    installed = base / "installation"
    (installed / "bin").mkdir(parents=True)
    (installed / "lib").mkdir()
    tool = installed / "bin" / helper.name
    app = installed / "bin/romm-on-demand-desktop"
    engine = installed / "lib/libromm.so.1"
    shutil.copy2(helper, tool)
    shutil.copy2(desktop, app)
    env = os.environ.copy()
    for name in tuple(env):
        if name.startswith("ROMM_TEST_"):
            env.pop(name)
    env["XDG_DATA_HOME"] = str(base / "test-state")
    old_app = identity(app)
    key = base / "test-key.pem"
    run(Path("openssl"), "genpkey", "-algorithm", "ED25519", "-out", key)
    public = run(Path("openssl"), "pkey", "-in", key, "-pubout", "-outform", "DER")[-32:].hex()
    provenance = "a" * 40
    manifest, signature, archive = (base / name for name in ("manifest.json", "manifest.sig", "update.tar.gz"))

    def package(version="1.2.3", library=upgrade, defect="", abi=1):
        metadata = {"version": version, "platform": "linux-amd64", "abi": abi, "source_commit": provenance}
        with tarfile.open(archive, "w:gz") as tar:
            def add(name, data):
                info = tarfile.TarInfo(name)
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
            tar.add(library, arcname="libromm.so.1")
            add("engine.json", json.dumps(metadata).encode())
            add("licenses/RomM-Engine.txt", b"Fixture license from existing native test input")
            if defect == "duplicate":
                add("engine.json", b"duplicate")
            if defect == "path":
                add("../escape", b"outside")
            if defect == "absolute":
                add("/absolute", b"outside")
            if defect in {"link", "hardlink", "device"}:
                link = tarfile.TarInfo("licenses/hostile.txt")
                link.type = {"link": tarfile.SYMTYPE, "hardlink": tarfile.LNKTYPE,
                             "device": tarfile.CHRTYPE}[defect]
                link.linkname = "../../escaped"
                tar.addfile(link)
            if defect == "oversized":
                add("licenses/oversized.txt", bytes(1048577))
            if defect == "executable":
                add("licenses/tool.exe", b"unexpected executable file")
        if defect == "malformed":
            archive.write_bytes(b"not gzip")
        archived = identity(archive)
        library_hash = identity(library)
        if defect == "component_hash":
            library_hash["sha256"] = "0" * 64
        if defect == "provenance":
            metadata["source_commit"] = "b" * 40
        manifest.write_text(json.dumps({"schema": 1, "engine": {**metadata, "packages": {"linux-amd64": {
            **archived, "format": "tar.gz", "library": "libromm.so.1",
            "library_sha256": library_hash["sha256"], "library_size": library_hash["size"],
            "url": "http://127.0.0.1/update.tar.gz",
        }}}}))
        run(Path("openssl"), "pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", manifest, "-out", signature)
        if defect == "signature":
            data = signature.read_bytes()
            signature.write_bytes(bytes([data[0] ^ 1]) + data[1:])
        if defect == "archive_hash":
            data = archive.read_bytes()
            archive.write_bytes(data[:-1] + bytes([data[-1] ^ 1]))

    def check(status=0):
        run(tool, "--check", manifest, signature, public, archive, status=status, env=env)

    # Offline installation uses the native baseline and retains a newer compatible engine.
    run(tool, "--installer-engine", baseline, env=env)
    assert identity(engine) == identity(baseline)
    package()
    check()
    for defect in ("duplicate", "path", "absolute", "link", "hardlink", "device", "executable",
                   "oversized", "malformed", "component_hash", "provenance", "signature", "archive_hash"):
        package(defect=defect)
        check(1)
    package(abi=2)
    check(1)
    package(library=baseline)
    check(1)
    package(version="1.0.0", library=baseline)
    check(1)
    assert identity(app) == old_app and identity(engine) == identity(baseline)
    shutil.copy2(upgrade, engine)
    run(tool, "--installer-engine", baseline, env=env)
    assert identity(engine) == identity(upgrade)

    # Simulate a crash immediately after committing the candidate but before its runtime probe.
    previous = engine.with_name("libromm.so.1.previous")
    shutil.copy2(baseline, previous)
    journal = installed / ".romm-update-transaction.json"
    journal.write_text(json.dumps({"component": "engine", "phase": "replacing", "files": [
        {"path": "lib/libromm.so.1", "previous": {**identity(previous), "permissions": 0x6644},
         "next": identity(engine)}]}))
    run(tool, "--recover", env=env)
    assert identity(engine) == identity(baseline) and identity(app) == old_app
    assert not previous.exists() and not journal.exists()
    run(tool, "--remove-installer-engine", env=env)
    assert not engine.exists() and identity(app) == old_app
    # Apply a real signed archive, then observe and stop the restarted fixture
    # desktop in this disposable installation only.
    run(tool, "--installer-engine", baseline, env=env)
    package()
    exited = subprocess.Popen(["true"])
    exited.wait()
    env["QT_QPA_PLATFORM"] = "offscreen"
    env["XDG_CONFIG_HOME"] = str(base / "test-config")
    result = subprocess.run([str(tool), "--apply", str(manifest), str(signature), public,
                             str(archive), str(exited.pid)], env=env, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL, timeout=40)
    restarted = set()
    try:
        for _ in range(40):
            for process in Path("/proc").iterdir():
                if process.name.isdigit():
                    try:
                        if (process / "exe").readlink() == app:
                            restarted.add(int(process.name))
                    except (FileNotFoundError, PermissionError, ProcessLookupError):
                        pass
            if restarted:
                break
            time.sleep(0.05)
        assert result.returncode == 0 and restarted
        assert identity(engine) == identity(upgrade) and identity(app) == old_app
        assert not previous.exists() and not journal.exists()
    finally:
        for pid in restarted:
            try:
                os.kill(pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
    assert not (base / "escape").exists()
    print("Signed archive, installer baseline, no downgrade and interrupted recovery regressions passed")
