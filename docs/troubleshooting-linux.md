# Linux troubleshooting: Desktop starts at login but does not connect

## Symptoms

On some Linux desktop sessions, RomM-On-Demand Desktop may start at login but:

- the tray icon does not appear;
- the server does not automatically connect, even when automatic connection is enabled; or
- the configured virtual library is not mounted.

If the same application works normally when launched manually after login, the desktop panel, tray host or network may not have been ready when autostart ran.

An optional 15-second startup delay resolved all three symptoms on a tested Raspberry Pi 5 running Raspberry Pi OS (Debian 13, ARM64, Labwc/Wayland). This is an environment-specific workaround, not a required installation step or a confirmed engine defect. Other desktop environments may behave differently.

## Before applying the workaround

1. Confirm that **Start at Login** and **Auto Connect** are enabled in Desktop and that the server connection has been saved.
2. Launch Desktop manually once the graphical session has finished starting. Confirm that the tray icon appears, the server connects and the configured library is accessible.
3. If manual launch also fails, investigate that failure first. A startup delay will not fix invalid credentials, missing tray support, unreachable servers or filesystem errors.

If an instance started at login, quit it normally from its tray menu before launching another instance. If the tray is missing, verify that no library is mounted and no emulator is using it before stopping the process.

## Apply the optional 15-second delay

Download the [Linux startup delay script](../scripts/linux-autostart-delay.py) from this repository, then run it as your normal desktop user. Python 3 is required; no root privileges are needed.

Alternatively, download and run it from a terminal:

```bash
curl -fL -o linux-autostart-delay.py \
  https://raw.githubusercontent.com/joonboi/RomM-On-Demand-Desktop/main/scripts/linux-autostart-delay.py
python3 linux-autostart-delay.py
```

The script:

- uses the existing per-user production Desktop autostart entry, respecting `XDG_CONFIG_HOME`;
- makes a backup and preserves the original executable command and arguments;
- adds a 15-second delay only when Desktop is launched through autostart;
- can be run again without adding another delay;
- does not change application settings, server credentials, engine files, or system services.

It does not enable autostart if the entry is missing or disabled.

Quit Desktop normally, then log out and back in or reboot. Wait for the desktop to load and the delayed launch to complete. Confirm that the tray icon appears and the library mounts.

The delay starts when the graphical session invokes the autostart entry, not when the machine first powers on. The connection and library initialization can take additional time.

## Remove the delay

Run the same script with:

```bash
python3 linux-autostart-delay.py --remove
```

This restores the original startup command while preserving other current autostart settings. The backup remains available for reference.

If you disable and re-enable Start at Login, Desktop may recreate its original autostart entry. Reapply the script if the workaround is still needed. If you already implemented your own startup delay, remove that before applying this script to avoid stacking delays.

If the workaround does not help, remove it and report your Linux distribution, desktop environment, Desktop version, and whether a manual launch succeeds at [GitHub Issues](https://github.com/joonboi/RomM-On-Demand-Desktop/issues). Do not include passwords or authentication tokens.
