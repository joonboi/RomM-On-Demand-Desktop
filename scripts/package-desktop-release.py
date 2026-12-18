#!/usr/bin/env python3
"""Create signed full-runtime desktop update archives from validated payload directories."""
import argparse
import importlib
import re
import subprocess
import tarfile
from pathlib import PurePosixPath

release = importlib.import_module("package-engine-release")
WINDOWS_DIRS = {"generic", "iconengines", "imageformats", "networkinformation",
                "platforms", "styles", "tls", "translations", "licenses"}


def runtime_path(path, platform):
    top = path.split("/")[0]
    leaf = path.split("/")[-1].lower()
    if platform == "macos-universal2":
        return path.startswith("RomM-On-Demand Desktop.app/Contents/")
    if leaf == "romm.dll" or leaf.startswith("libromm.") or leaf.endswith(".previous"):
        return False
    if top == "licenses" and (leaf == "romm-engine.txt" or
                              (leaf.startswith("vcpkg-") and not leaf.startswith("vcpkg-updater-"))):
        return False
    if platform.startswith("windows-"):
        return top in WINDOWS_DIRS or ("/" not in path and (
            leaf.endswith(".dll") or path in {"romm-on-demand-desktop.exe",
            "romm-engine-maintenance.exe", "romm-on-demand-desktop.ico", "qt.conf"}))
    if platform.startswith("linux-"):
        return path in {"bin/romm-on-demand-desktop", "bin/romm-engine-maintenance", "bin/qt.conf",
                        "romm-on-demand-desktop.svg", "romm-on-demand-desktop.desktop"} or (
            top in {"lib", "plugins", "share", "licenses"} and "/" in path)
    return False


def verify_macos_bundle(bundle, signing_mode):
    # The update manifest is independently signed with the project's pinned
    # Ed25519 key in both modes. Apple notarization is only possible for
    # Developer ID releases, not the explicitly configured ad-hoc builds.
    subprocess.run(["codesign", "--verify", "--deep", "--strict", "--all-architectures",
                    str(bundle)], check=True)
    if signing_mode == "DEVELOPER_ID":
        subprocess.run(["xcrun", "stapler", "validate", str(bundle)], check=True)
    elif signing_mode == "ADHOC":
        description = subprocess.run(["codesign", "-dv", "--verbose=4", str(bundle)],
                                     check=True, capture_output=True, text=True)
        if "Signature=adhoc" not in description.stdout + description.stderr:
            raise SystemExit("Expected an ad-hoc signed macOS application")
    else:
        raise SystemExit(f"Unsupported macOS signing mode: {signing_mode}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    release.add_arguments(parser)
    parser.add_argument("--minimum-engine", default="1.0.0", type=release.stable_version)
    parser.add_argument("--macos-signing-mode", choices=("DEVELOPER_ID", "ADHOC"),
                        default="DEVELOPER_ID")
    args = parser.parse_args()
    platforms = args.platform or list(release.PLATFORMS)
    args.output.mkdir(parents=True, exist_ok=False)
    packages = {}
    for platform in dict.fromkeys(platforms):
        source = args.input / platform
        provenance = dict(line.split("=", 1) for line in (source / "source-revisions.txt").read_text().splitlines())
        if provenance.get("layout") != "shared-engine-v1" or provenance.get("desktop_commit") != args.commit:
            raise SystemExit(f"{platform}: incompatible native payload provenance")
        if platform == "macos-universal2":
            bundle = source / "RomM-On-Demand Desktop.app"
            verify_macos_bundle(bundle, args.macos_signing_mode)
        filename = f"RomM-Desktop-Update-{args.version}-{platform}.tar.gz"
        archive = args.output / filename
        files = {}
        with tarfile.open(archive, "w:gz", dereference=False) as tar:
            for entry in sorted(source.rglob("*")):
                path = entry.relative_to(source).as_posix()
                if not runtime_path(path, platform):
                    continue
                if entry.is_symlink():
                    frameworks = source / "RomM-On-Demand Desktop.app/Contents/Frameworks"
                    target = entry.readlink().as_posix()
                    if (platform != "macos-universal2" or PurePosixPath(target).is_absolute() or
                            not entry.is_relative_to(frameworks) or
                            not entry.resolve(strict=True).is_relative_to(frameworks.resolve())):
                        raise SystemExit(f"Unexpected runtime link: {entry}")
                    files[path] = {"link": target}
                    tar.add(entry, arcname=path, recursive=False)
                    continue
                if entry.is_dir():
                    continue
                if not entry.is_file() or not re.fullmatch(r"[A-Za-z0-9_.+@ /-]+", path):
                    raise SystemExit(f"Unexpected runtime entry: {entry}")
                identity = release.file_identity(entry)
                executable = bool(entry.stat().st_mode & 0o111) or (
                    platform.startswith("windows-") and path.endswith(".exe"))
                files[path] = {**identity, "executable": executable}
                with entry.open("rb") as stream:
                    member = tar.gettarinfo(str(entry), arcname=path)
                    member.mode = 0o755 if executable else 0o644
                    tar.addfile(member, stream)
        required = ({"bin/romm-on-demand-desktop", "bin/romm-engine-maintenance", "bin/qt.conf",
                     "plugins/platforms/libqxcb.so"} if platform.startswith("linux-") else
                    {"romm-on-demand-desktop.exe", "romm-engine-maintenance.exe",
                     "Qt6Core.dll", "platforms/qwindows.dll"})
        if platform == "macos-universal2":
            required = {f"RomM-On-Demand Desktop.app/Contents/{filename}" for filename in
                        ("Info.plist", "MacOS/romm-on-demand-desktop",
                         "MacOS/romm-engine-maintenance", "Frameworks/libromm.1.dylib")}
        elif not (source / "licenses/Desktop.txt").is_file():
            raise SystemExit(f"{platform}: missing desktop license")
        if not required.issubset(files):
            raise SystemExit(f"{platform}: incomplete desktop runtime")
        if len(files) > 4096 or sum(item.get("size", 0) for item in files.values()) > 1500 * 1024 * 1024:
            raise SystemExit(f"{platform}: desktop inventory exceeds staging bounds")
        packages[platform] = {"format": "tar.gz", **release.file_identity(archive),
                              "url": ("https://github.com/joonboi/RomM-On-Demand-Desktop/"
                                      f"releases/download/v{args.version}/{filename}"),
                              "files": files}
    release.write_signed_release(args.output, {"schema": 1, "desktop": {"version": args.version,
        "source_commit": args.commit, "engine_abi": 1, "minimum_engine": args.minimum_engine,
        "packages": packages}}, args.signing_key, args.trust_anchor)


if __name__ == "__main__":
    main()
