# OpenMware

[简体中文](README.zh-CN.md)

An open-source C++20 reimplementation of the "Mware" engine used by several Japanese visual novels. It runs original game archives and Squirrel scripts directly — you only need a legitimately owned copy of the game.

**This repository contains no game data or assets.** Decryption keys for the currently supported games are kept in `keys.local.txt` (private repository; remove it before making the repository public).

## Supported Games

| Game | Archive / Engine Variant | Notes |
| --- | --- | --- |
| *You and Me and Her* (*君与彼女与彼女之恋*, Steam Chinese release) | NPK3 (AES-256 + zstd), newer Mware | Title, prologue, main routes, 2nd-playthrough dark route (with its separate UI), and 3rd-playthrough scenes/effects are playable |
| *The Song of Saya* (*沙耶之歌*) | NPK2 (DEFLATE/zlib), legacy Mware | Loads `N4_sys.npk`, `setting.ini` screen size (`1280x960` 4:3), `.nps` text scripts, per-mille colors, `SCREEN` sprites, and save thumbnails |

> OpenMware is still under active development. Not every route has been played through to completion, so missing native stubs or minor visual/script glitches may still occur.

## Platforms

| Platform | GPU Backend | Launcher |
| --- | --- | --- |
| Windows | Direct3D 12 (Vulkan fallback) | Qt |
| macOS (Retina) | Metal | SwiftUI |
| Linux | Vulkan | Qt |
| Android | Vulkan | Jetpack Compose |
| iOS | Metal | SwiftUI |

Windows (Direct3D 12) and macOS (Metal) are regularly tested on real hardware. Linux, Android, and iOS build in CI (and Android/iOS run in-process via `libmware`) with lighter runtime testing.

## Features

* **Archives & scripting**: NPK2 (zlib/DEFLATE) and NPK3 (AES-256 + zstd) readers; Squirrel 2.2.4 VM with 32-bit integers and bytecode, native-width pointers, and reimplemented game natives (including legacy N1/NPS script APIs).
* **Rendering**: SDL3 GPU renderer (Direct3D 12, Metal, Vulkan) with HLSL shaders pre-compiled to DXIL, MSL, and SPIR-V; masks, pivot/transform hierarchies, bezier paths, blend modes, and blur/colour/warp effects; Retina rendering on macOS.
* **Text & media**: FreeType font metrics and outline rasterization (with host CJK fallback when a game ships no font), rich text markup, and FFmpeg for audio/video (WMV3/VC-1), image decoding, and PNG output.
* **Gameplay & diagnostics**: VM-snapshot save/load, quick save, skip/auto mode, story-triggered exit/resume, byte-budgeted texture and audio caches, per-game run logs, and a startup diagnostic banner:
  ```text
  OpenMware 0.3.2 | macOS (metal) | SDL 3.4.22 | FFmpeg n9.1 | FreeType 2.15.0 | zstd 1.6.0 | zlib 1.2.12 | Squirrel 2.2.4 stable | 1280x720
  ```

### Migrating existing saves

The VM now writes OMWS v2 snapshots. Keep a backup and convert each unzipped v1 snapshot file with
`python3 scripts/convert_save.py old.dat new.dat` before loading it. See [Save format](docs/save-format.md) for limits and verification.

## Building

CMake fetches and builds pinned source versions of SDL3, zstd, FreeType, and FFmpeg. Apple and Android use system zlib; other platforms build `zlib-ng` from source.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

See [docs/building.md](docs/building.md) for platform-specific setup (Windows MSYS2 for FFmpeg, Android NDK, Xcode) and shader regeneration. Versioned app packages are produced by the scripts under `scripts/` and `.github/workflows/build.yml`.

## Running

Start the native **OpenMware** launcher for your platform, add a game folder and its keys file once, and press Play.

You can also invoke the command-line player (`openmware-player`) directly:

```bash
openmware-player "/path/to/game" --keys keys.local.txt --data-dir ./data
```

See [docs/running.md](docs/running.md), [docs/launchers.md](docs/launchers.md), and [docs/mobile.md](docs/mobile.md) for details.

## Repository Layout

| Path | Contents |
| --- | --- |
| `src/` | Core engine libraries (`archive`, `game`, `render`, `audio`, `video`, `script`, `api`) |
| `apps/` | `openmware-player` CLI executable and developer test apps (`scriptrun`, `gpu_demo`) |
| `include/mware/` | `libmware` C API used by the launchers |
| `launcher/` | Native launchers: Qt (Windows, Linux), SwiftUI (macOS, iOS), Jetpack Compose (Android) |
| `shaders/` | HLSL sources and pre-compiled `prebuilt/{spv,dxil,msl}` |
| `third_party/squirrel2` | Squirrel 2.2.4 fork with 32-bit game values and native-width pointers |
| `cmake/` | Dependency definitions (`SDL3`, `zstd`, `zlib`, `FreeType`, `FFmpeg`) and shader build rules |
| `tools/`, `scripts/` | Archive extractor (`npktool`), script disassembler (`nutdis`), packaging, and RE helpers |
| `docs/` | Build, format, rendering, script, and debugging notes |
| `.github/workflows/` | CI builds for Windows, Linux, macOS, Android, and iOS |

## Legal

OpenMware is an independent project, not affiliated with or endorsed by the original developers or publishers. Do not use it with data you do not own.

Source code is licensed under **GPL-3.0-or-later** ([LICENSE](LICENSE)). Third-party dependencies keep their own licenses — see [docs/third-party.md](docs/third-party.md). The license covers only this repository and excludes all game data, scripts, art, and audio.
