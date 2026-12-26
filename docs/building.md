# Building

CMake builds bundled dependencies from pinned source archives.

| Library | How | Trimmed to |
| --- | --- | --- |
| SDL3 3.4.22 | FetchContent, static (shared `libSDL3.so` on Android) | no joystick/haptic/camera/sensor/tray/dialog/renderer/OpenGL, no tests/examples/install or bundled image codecs |
| zstd 1.5.7 | FetchContent, static | decompressor only |
| zlib | System zlib on macOS, iOS and Android. Other platforms use static zlib-ng 2.3.3 via FetchContent. | NPK2 raw DEFLATE, compressed fonts in FreeType and PNG coding in FFmpeg |
| FreeType 2.14.3 | FetchContent, static | font metrics and outline rasterization |
| FFmpeg n9.1 | ExternalProject (configure + make), **shared** (LGPL; `-DOMW_FFMPEG_SHARED=OFF` for a private static build), see [third-party.md](third-party.md) | ASF and Ogg demuxers, WMV3/VC-1, WMA2/WMA Pro, Vorbis, WebP, PNG and MJPEG decoders, PNG encoder, swscale and swresample |

Versions and SHA-256 hashes are in `cmake/Dependencies.cmake` and `cmake/FFmpeg.cmake`. The first configure needs network access.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Per platform

* **Windows (MSVC)**: FFmpeg is configured by its own `configure` script, which needs a POSIX shell: install MSYS2 (`pacman -S make diffutils nasm`). Rename `usr\bin\link.exe` away so MSVC's linker wins, and run CMake from a VS developer prompt. `OMW_MSYS2_ROOT` overrides `C:\msys64`. Shortcut for experiments: `-DOMW_FFMPEG_ROOT=<prefix>` uses an existing FFmpeg instead (DLLs next to it are copied). An external build must also use zlib-ng if its FFmpeg libraries are to avoid linking to system zlib.
* **Linux**: needs the usual SDL3 development packages (X11/Wayland, ALSA/Pulse, ...), `make`, and `nasm` for the fast paths (optional); for the launcher also `qt6-base-dev`. `scripts/linux/package.sh build` makes `dist/OpenMware-linux-x64.tar.gz`.
* **Qt launcher (Windows, Linux)**: add `-DOMW_BUILD_LAUNCHER=ON` (needs Qt 6.4+ Widgets, found through `CMAKE_PREFIX_PATH`/`Qt6_DIR`); on Windows run `windeployqt OpenMware.exe` to copy the Qt DLLs next to it. Qt stays dynamic (LGPL), see [third-party.md](third-party.md).
* **macOS / iOS / Android**: use the scripts, they build the engine and the native launcher app around it: `scripts/apple/build.sh macos|ios` and `scripts/android/build.sh debug|release`. See [launchers.md](launchers.md).

The CI workflow `.github/workflows/build.yml` runs exactly these commands.

## Shaders

The 2D shaders are HLSL (`shaders/hlsl`). They are compiled once with SDL_shadercross into the three formats SDL_GPU backends take and the results are committed: `shaders/prebuilt/{spv,dxil,msl}`. A build copies the sets its platform needs to `<build>/shaders` (Windows: spv + dxil, Linux/Android: spv, Apple: msl; override with `-DOMW_SHADER_FORMATS=all`).

After changing HLSL, rebuild the sets with a `shadercross` executable on PATH (or `-DOMW_SHADERCROSS=<exe>`):

```bash
cmake -S . -B build -DOMW_REGEN_SHADERS=ON
cmake --build build --target omw_shaders_regen
```

Apple release packages require Xcode's Metal toolchain (`xcodebuild -downloadComponent MetalToolchain`). Each SDK builds one `shaders.metallib` with an `omw_<shader>` entry point per shader. The packaging script copies only this library. Standalone CMake builds can still copy MSL sources when the compiler is unavailable.

The Direct3D 12 (DXIL) and macOS Metal sets have been tested on hardware.
