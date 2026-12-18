<div align="center">

<img src="assets/icons/connected.svg" alt="RomM On-Demand Desktop" width="128">

# RomM On-Demand Desktop

**Your RomM library. Available on demand.**

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![GitHub Release](https://img.shields.io/github/v/release/joonboi/RomM-On-Demand-Desktop)](https://github.com/joonboi/RomM-On-Demand-Desktop/releases)
[![Engine](https://img.shields.io/badge/Engine-RomM%20On--Demand-purple)](https://github.com/joonboi/RomM-On-Demand)

Linux · Windows · macOS

</div>

## What is RomM On-Demand Desktop?

RomM On-Demand Desktop is an independent, open-source
desktop application that connects to your self-hosted
[RomM](https://romm.app/) server and exposes your game
library through a virtual filesystem.

Instead of downloading your entire ROM collection to
every computer, you can access games through a locally
mounted library while the RomM On-Demand Engine retrieves
and caches game data as needed.

Compatible emulators and frontends can access this
library through normal filesystem paths.

## Features

- On-demand access to games, updates, DLC, BIOS and firmware.
- Progressive game data retrieval and local caching.
- Native virtual filesystem integration.
- System tray integration and update notifications.
- Visible ROMs and Firmware directories.
- Update dialogs with version information and release notes.
- Configurable application and cache settings.
- Library connection and refresh controls.
- Native graphical installers.
- Independent desktop and engine versioning.
- Signed update package verification.
- Native C++ and Qt6 application.

## Supported platforms

| Operating system | Architectures | Filesystem integration |
| --- | --- | --- |
| Linux | AMD64, ARM64 | FUSE 3 |
| Windows 10 or later | AMD64, ARM64 | WinFsp |
| macOS 13 or later | Intel, Apple Silicon | macFUSE |

Platform compatibility and validation coverage may vary.

## Download

New users can download the installer for their operating system from the
[installer release](https://github.com/joonboi/RomM-On-Demand-Desktop/releases/tag/v1.0.0).

Existing users can select **Check for Updates** from the system tray
to install the latest Desktop and engine versions independently.

The latest
[application releases](https://github.com/joonboi/RomM-On-Demand-Desktop/releases/latest)
contain signed application update packages, not standalone installers.

## Getting started

1. Install RomM On-Demand Desktop.
2. Launch the application.
3. Connect to your RomM server using your credentials.
4. Open your mounted game library.
5. Configure your compatible emulator or frontend to
   access games from that library.

An accessible RomM server and a valid RomM account
are required.

Network performance, local cache configuration and
emulator compatibility can affect the experience.

### Linux

The graphical installer manages supported system
dependencies and desktop integration.

### Windows

WinFsp provides the virtual filesystem integration.
A system restart may be required following installation.

### macOS

macFUSE provides the virtual filesystem integration.
macOS may require approval of the filesystem extension.

The initial macOS distribution uses ad hoc code signing
and is not notarized by Apple.

## Independent engine updates

The application uses the separately maintained
[RomM On-Demand Engine](https://github.com/joonboi/RomM-On-Demand).

The desktop application and engine are independently
versioned, allowing compatible engine updates without
requiring a complete desktop application reinstall.

Updates are verified before installation to confirm they are genuine and intact.

## Building from source

The application requires:

- CMake 3.20 or newer.
- A C++17-compatible compiler.
- Qt 6.5 or newer.
- RomM Engine SDK 1.0.0 or newer.
- OpenSSL, libarchive and zlib.
- The appropriate platform filesystem development SDK.

Additional dependency requirements are documented in
[packaging/common/dependencies.conf](packaging/common/dependencies.conf).

With the required dependencies and engine SDK installed,
a development build can be configured using:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

The engine SDK and Qt installation may need to be
provided through CMAKE_PREFIX_PATH.

Production builds require additional release trust
configuration.

## Related projects

- [RomM On-Demand Engine](https://github.com/joonboi/RomM-On-Demand)
- [RomM](https://github.com/rommapp/romm)

## License

RomM On-Demand Desktop is distributed under the
[MIT License](LICENSE).

The original RomM name and artwork remain the property
of their respective owners. See
[Artwork Attribution](assets/icons/ATTRIBUTION.md).

RomM On-Demand is an independent, unofficial project
and is not an official RomM application.

## Feedback and contributions

Bug reports, compatibility reports, suggestions and
contributions are welcome through
[GitHub Issues](https://github.com/joonboi/RomM-On-Demand-Desktop/issues).

## Build provenance

See [Build Provenance](docs/BUILD-PROVENANCE.md) for the original v1.0.0 platform build revisions.
