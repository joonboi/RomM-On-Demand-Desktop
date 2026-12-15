# Desktop v1.0.0 Build Provenance

All five native desktop distributions were built against
RomM On-Demand Engine v1.0.0.

Engine source commit:
c30a94c56395ef5f2158de9e69d92f4737288030

## Original desktop build revisions

| Platform | Original development revision |
| --- | --- |
| Linux AMD64 | 5bde218 |
| Linux ARM64 | 5bde218 |
| Windows AMD64 | 44577d9 |
| Windows ARM64 | 44577d9 |
| macOS Universal 2 | 410429e plus production patch |

The public repository contains a consolidated source
snapshot incorporating platform-specific corrections
and subsequent installer improvements.

The original macOS production patch was verified against
the SHA256 recorded in its distributed archive:

543c6560c3df35373f495da46ecbe1957ec48fa7cb008db371feaf3090b19066

The macOS distribution uses ad hoc code signing.
It is not Apple-notarized.

## Application source reconstruction

The provenance directory contains reverse patches for
recovering the original Linux and Windows application
source from the initial public source snapshot.

These patches cover application source, assets and
CMake configuration, not the complete historical build
environment or installer packaging.

They do not guarantee byte-for-byte reproducible builds.

The original development revisions are recorded for
traceability. Private development history is not included
in this public repository.
