<div align="center">

<img src="assets/icons/connected.svg" alt="RomM-On-Demand Desktop" width="128">

# RomM-On-Demand Desktop

**Your RomM library. Available on demand.**

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![GitHub Release](https://img.shields.io/github/v/release/joonboi/RomM-On-Demand-Desktop)](https://github.com/joonboi/RomM-On-Demand-Desktop/releases)
[![Engine](https://img.shields.io/badge/Engine-RomM%20On--Demand-purple)](https://github.com/joonboi/RomM-On-Demand)

Linux · Windows · macOS

</div>

RomM-On-Demand Desktop is an independent, open-source application that brings your self-hosted [RomM](https://romm.app/) library to your computer.

Instead of downloading your entire collection to each device, you can browse your mounted library and open games in compatible emulators and frontends. The [RomM-On-Demand engine](https://github.com/joonboi/RomM-On-Demand) retrieves and caches the data as needed.

## Features

- On-demand access to games, updates, DLC, BIOS and firmware.
- A mounted library that works with regular file paths.
- Separate ROM and firmware folders.
- Configurable cache settings.
- Library refresh and connection controls from the system tray.
- Update notifications and release notes.
- Independently updatable application and engine.
- Graphical installers for Linux, Windows and macOS.

## Download

**New users:** download your platform's installer from the [v1.0.0 installer release](https://github.com/joonboi/RomM-On-Demand-Desktop/releases/tag/v1.0.0).

| Operating system | Installer | Architectures |
| --- | --- | --- |
| Linux | `RomM-On-Demand-Desktop-Linux.run` | AMD64, ARM64 |
| Windows 10+ | `RomM-On-Demand-Desktop-Windows.exe` | AMD64, ARM64 |
| macOS 13+ | `RomM-On-Demand-Desktop-macOS.dmg` | Intel, Apple Silicon |

After installing, choose **Check for Updates** from the system tray to install the latest application and engine versions. The [latest desktop release](https://github.com/joonboi/RomM-On-Demand-Desktop/releases/latest) contains update packages, not new standalone installers.

## Getting started

1. Install and launch RomM-On-Demand Desktop.
2. Connect to your RomM server.
3. Open your mounted library.
4. Point your compatible emulator or frontend to its game folders.

The library is organized as:

```text
ROMs/<platform>/
Firmware/<platform>/
```

If you are updating from an older version, you may need to adjust your emulator's library paths.

A working RomM server and account are required. Network speed, cache settings and emulator compatibility affect the experience.

### Platform notes

- **Linux:** the installer manages supported system dependencies and uses FUSE 3.
- **Windows:** the application uses WinFsp; a restart may be needed. Native Windows ARM64 execution was not hardware-validated for the initial installer release.
- **macOS:** macFUSE may require additional system approval. The initial installer is not Apple-notarized.

## Building from source

You will need CMake 3.20+, a C++17 compiler, Qt 6.5+, the RomM-On-Demand engine SDK, and the development dependencies listed in [dependencies.conf](packaging/common/dependencies.conf).

With the required dependencies installed:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

If necessary, provide the engine SDK and Qt installation through CMAKE_PREFIX_PATH. Official updates are verified before installation. Source builds are intended for developers and are separate from the official release packages.

See [Build Provenance](docs/BUILD-PROVENANCE.md) for the original v1.0.0 platform build revisions.

## Feedback and contributions

Suggestions, bug reports and compatibility reports are welcome through [GitHub Issues](https://github.com/joonboi/RomM-On-Demand-Desktop/issues).

## Acknowledgements and license

RomM-On-Demand Desktop is an independent, unofficial project and is not affiliated with or endorsed by the RomM project.

The original RomM name and artwork remain the property of their respective owners. See [Artwork Attribution](assets/icons/ATTRIBUTION.md).

This project is developed with AI assistance, guided by the maintainer's requirements, testing and review.

Licensed under the [MIT License](LICENSE).
