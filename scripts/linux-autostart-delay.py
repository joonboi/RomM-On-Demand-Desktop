#!/usr/bin/env python3
"""Opt-in 15-second delay for RomM-On-Demand Desktop's Linux autostart."""

import argparse
import os
from pathlib import Path
import re
import stat
import sys
import tempfile


WRAPPER = b'''#!/bin/sh
# Delay only the XDG autostart invocation, not manual launches.
sleep 15
exec "$@"
'''


def desktop_quote(value):
    """Quote an executable path for the Desktop Entry Exec field."""
    # Exec-level quoting, then Desktop Entry string escaping.
    value = (value.replace("\\", "\\\\")
             .replace('"', '\\"')
             .replace('`', '\\`')
             .replace('$', '\\$')
             .replace('%', '%%'))
    return ('"' + value + '"').replace('\\', '\\\\')


def write_atomic(path, data, mode):
    """Replace a file atomically, on the same filesystem."""
    fd, temporary = tempfile.mkstemp(prefix="." + path.name + "-", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            os.fchmod(stream.fileno(), mode)
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--remove", action="store_true",
                        help="Remove the delay and restore the original Exec command.")
    args = parser.parse_args()

    if sys.platform != "linux" or os.geteuid() == 0:
        parser.error("Run as your regular Linux desktop user, without sudo.")

    config = Path(os.environ.get("XDG_CONFIG_HOME", ""))
    if not config.is_absolute():
        config = Path.home() / ".config"

    entry = config / "autostart" / "romm-on-demand-desktop.desktop"
    backup = entry.with_name(entry.name + ".before-delay")
    helper = config / "RomM-On-Demand" / "linux-autostart-delay.sh"
    prefix = desktop_quote(str(helper)) + " "

    if entry.is_symlink() or not entry.is_file():
        parser.error(
            f"No regular autostart entry at {entry}. Enable Start at Login "
            "in RomM-On-Demand Desktop first. This tool does not enable autostart."
        )

    contents = entry.read_bytes().decode("utf-8")
    matches = list(re.finditer(r"^Exec=([^\r\n]+)(?=\r?$)", contents, re.MULTILINE))
    if len(matches) != 1 or not matches[0].group(1).strip():
        parser.error("Expected exactly one nonempty Exec entry. No changes made.")

    match = matches[0]
    command = match.group(1)
    mode = stat.S_IMODE(entry.stat().st_mode)
    already_delayed = command.startswith(prefix)

    def set_command(new_command):
        changed = contents[:match.start(1)] + new_command + contents[match.end(1):]
        write_atomic(entry, changed.encode("utf-8"), mode)

    def helper_matches():
        return (not helper.is_symlink() and helper.is_file()
                and helper.read_bytes() == WRAPPER)

    if args.remove:
        if not already_delayed:
            print("No delay from this tool is active. Autostart was not changed.")
            return
        set_command(command[len(prefix):])
        # Do not delete files a user has replaced or edited.
        if helper_matches():
            helper.unlink()
        print("Startup delay removed. Original Exec command restored.")
        return

    if re.search(r"(?im)^(?:Hidden=true|X-GNOME-Autostart-enabled=false)\s*$", contents):
        parser.error("Autostart is disabled. Enable Start at Login first.")

    if helper.is_symlink() or (helper.exists() and not helper_matches()):
        parser.error(f"Existing helper differs from expected content: {helper}. No changes made.")

    if not already_delayed and not backup.exists() and not backup.is_symlink():
        # Keep the first original entry, without overwriting an existing backup.
        with backup.open("xb") as stream:
            stream.write(contents.encode("utf-8"))
        backup.chmod(mode)

    helper.parent.mkdir(parents=True, exist_ok=True)
    write_atomic(helper, WRAPPER, 0o755)
    if not already_delayed:
        set_command(prefix + command)

    print("15-second startup delay enabled.")
    print(f"Autostart: {entry}")
    if backup.exists():
        print(f"Original entry backup: {backup}")
    print("Quit Desktop normally, then log out and back in or reboot to test.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, UnicodeError) as error:
        sys.exit(f"Unable to configure startup delay: {error}")
