# Third-party software

Nothing in the first table is stored in this repository. `tools/setup.py` downloads it from its official source at a fixed version.

| Project | Use | Licence |
| --- | --- | --- |
| [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp) `e33f267` | Recompiler and runtime | PolyForm Noncommercial 1.0.0 with [additional permissions](https://github.com/RetroPortingToolKit/psxrecomp/blob/main/PERMISSIONS.md) |
| [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui) `3a17a83` | Interface library | MIT |
| [OpenBIOS](https://github.com/grumpycoders/pcsx-redux) | Free console BIOS, part of PSXRecomp | MIT |
| [RetroPorting-Toolchains](https://github.com/RetroPortingToolKit/RetroPorting-Toolchains) 1.0.14 | LLVM-MinGW, CMake, Ninja, ccache, SDL3, zlib and Python | Each project's own licence |
| [libwebp](https://chromium.googlesource.com/webm/libwebp) | Image decoding in the runtime | BSD 3-Clause |

PSXRecomp is Copyright (c) 2026 Matthew Stanley. Its own dependencies are listed in its `THIRD_PARTY_ATTRIBUTION.md`, which is copied next to every game Philemon builds, along with the licences.

| In this repository | Use | Licence |
| --- | --- | --- |
| Barlow, Big Shoulders, IM Fell | Launcher fonts | SIL Open Font License 1.1, in `app/ui/fonts` |

The launcher uses [Tauri](https://tauri.app/) and other Rust crates, listed in `app/Cargo.lock`, under their own MIT, Apache-2.0 or compatible licences.
