# Building and releasing HippoPlayer

This document covers source builds, local installation, platform packages and releases. For prebuilt packages, see [INSTALL.md](INSTALL.md).

## Source build

For experimental local MSX playback, clone
[`digital-sound-antiques/libkss`](https://github.com/digital-sound-antiques/libkss)
recursively (tested at `f773522a5c88d4310690ef0ff3cd3ef1e91cf6c2`) and add
`-DHIPPO_LIBKSS_SOURCE=/absolute/path/to/libkss` to the CMake configure command.
Clear the option with `-DHIPPO_LIBKSS_SOURCE=` to return to the standard build.
The embedded playback drivers have separate terms from libkss; see its
`modules/drivers/README.md`. This option is disabled for release packages.

Two independent local playback options add other `.mus` families:

- With libkss enabled, set `-DHIPPO_FST_DRIVER=/absolute/path/to/FST2.BIN`
  for FAC SoundTracker 2. The supported replay driver is FAC's v1.0, as in
  [mus2kss](https://github.com/niekvlessert/mus2kss/tree/c296cff3c904322bed00d85dd9a3dc8a35a0f460).
  CMake checks the driver revision. Leave the file at that path for playback;
  it is not copied into the executable or installed.
- For Doom/DMX, point `-DHIPPO_ADLMIDI_SOURCE=/absolute/path/to/libADLMIDI`
  at [libADLMIDI](https://github.com/Wohlstand/libADLMIDI/tree/f742a3af174e6e3758d1519d227ae792ae5c6689).
  The local build uses the DOSBox emulator only: `-DUSE_NUKED_EMULATOR=OFF
  -DUSE_OPAL_EMULATOR=OFF -DUSE_JAVA_EMULATOR=OFF -DUSE_ESFMU_EMULATOR=OFF
  -DUSE_MAME_EMULATOR=OFF -DUSE_YMFM_EMULATOR=OFF -DWITH_XMI_SUPPORT=OFF
  -DBUILD_NO_GREY_BANKS=ON`.

### Requirements

- CMake 3.21 or newer and a C++20 compiler
- Qt 6.10+ with Widgets, Multimedia, Network, Concurrent and, on Linux, DBus
- Qt's FFmpeg multimedia backend for modern audio formats
- libarchive, zlib, libopenmpt and Game Music Emu development packages
- libsidplayfp 2.15+ or 3.x with reSIDfp (optional, for SID playback; 2.x also includes the lower-CPU reSID fallback)

On Fedora the development packages are `gcc-c++ cmake qt6-qtbase-devel qt6-qtmultimedia-devel libarchive-devel zlib-devel libopenmpt-devel game-music-emu-devel libsidplayfp-devel`. On Debian/Ubuntu use the equivalent `-dev` packages. If your distribution's Qt packages are too old, use a newer Qt SDK.

DefleMask `.dmf`, FamiTracker `.ftm` and Furnace `.fur` playback uses the embedded [Furnace](https://github.com/tildearrow/furnace) engine from `third_party/furnace`. Fetch it and its `extern/fmt` and `extern/adpcm` submodules before configuring. CMake applies `third_party/patches/furnace-engine-lib.patch` automatically.

```sh
git submodule update --init --depth 1 third_party/furnace
git -C third_party/furnace submodule update --init --depth 1 extern/fmt extern/adpcm
```

The Furnace engine is a large part of the build; compiling it takes a few minutes on a typical machine.

### Build and install

Linux and other Unix-like systems:

```sh
cmake -S . -B out -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build out --parallel
./out/hippo
```

To install locally, including the `hippo` binary, `.desktop` launcher and icon on Linux:

```sh
cmake --install out
```

## Moving a development checkout

The tracked Git repository and packaging scripts are portable; `build/` and
`out/` are ignored and hold machine-specific build trees, downloaded toolchains,
temporary test data and absolute RUNPATHs. On a new machine, clone the repository,
initialize the Furnace submodules described above, install the requirements and
projectM/presets, then configure a fresh build directory. Do not copy
`CMakeCache.txt` or compiled binaries to a different path or architecture. Local
test fixtures, custom local decoders and untracked reference files are not stored
in Git and need to be copied or rebuilt separately if wanted.

## Platform packaging

Packaging scripts for the release artifacts are in `packaging/`:

Before configuring HippoPlayer, build the bundled projectM 4 library and download its pinned preset/texture packs with `bash packaging/projectm/build-projectm.sh` (Linux/macOS), then add `build/projectm-deps` to `CMAKE_PREFIX_PATH`. The script verifies both edits to projectM 4.1.8 that preserve the host draw framebuffer. macOS packaging checks the selected library in `CMakeCache.txt` and compares its Mach-O UUID with the deployed dylib. Windows builds use the MSYS2 `mingw-w64-ucrt-x86_64-{libprojectm,glew}` packages and `bash packaging/projectm/fetch-presets.sh`. The portable package checks that the player and projectM import the same GLEW DLL. `-DHIPPO_PROJECTM_PRESETS=<dir>` can point CMake at a presets directory containing `presets/` if it is not `build/projectm-data`.

- **Linux AppImage:** build locally (x86_64 or ARM64), then run `bash packaging/linux/build-appimage.sh`. It installs into a temporary AppDir, downloads the matching pinned `linuxdeploy` and Qt plugin if needed, bundles Qt and the non-system libraries, and writes `out/appimage/HippoPlayer-<version>-linux-<arch>.AppImage` (`x86_64` or `aarch64`). Set `APPIMAGE_ARCH` if it differs from the build host. The script needs `curl`, `cmake` and `qmake` for the Qt installation being bundled; set `QMAKE` if `qmake` is not on `PATH`. CI uses Qt 6.10.3 and tests that playback advances for an M4A with cover art and a non-zero edit-list start. ARM64 AppImages are built on Ubuntu 24.04 and require glibc 2.38 or newer.
- **macOS DMG:** install Qt 6.10.3 with the Qt Online Installer (the macOS package is universal) and make its Qt root available as `QT_ROOT_DIR` (for example `<Qt install>/6.10.3/macos`). CMake and Ninja are included with the Xcode command-line tools or can be installed separately. Run `bash packaging/macos/build-deps.sh` to download and build static libarchive, libopenmpt and Game Music Emu plus a local shared libsidplayfp 2.16.1 for the current architecture with a macOS 14.0 deployment target. Then configure with `-G Ninja -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR;$PWD/build/macos-deps;$PWD/build/projectm-deps"`, build, and run `bash packaging/macos/package.sh`. The script runs `macdeployqt`, copies Qt, its plugins and FFmpeg into `HippoPlayer.app`, checks that no dylib points outside the bundle, ad-hoc signs it and builds the DMG and unsigned PKG installer. Building the support libraries from source avoids Homebrew, whose current Intel formula updates no longer ship macOS bottles. The resulting DMG targets macOS 14 or newer.
- **Windows portable ZIP and installer:** build in an MSYS2 UCRT64 shell with `git zip mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-multimedia,qt6-multimedia-ffmpeg,libarchive,libopenmpt,libgme,libsidplayfp,zlib}`. Run `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$MINGW_PREFIX"`, `cmake --build build --parallel`, then `bash packaging/windows/package.sh`. The script builds the native root launcher, organizes application binaries under `app/`, Qt plugins under `plugins/`, assets under `resources/`, licenses under `licenses/`, runs `windeployqt` and adds `qt.conf`. Then install Inno Setup 6 and run `bash packaging/windows/build-installer.sh` to create the installer EXE from that folder. Both packages run without MSYS2 installed.

## Release workflow

The GitHub release workflow `.github/workflows/release.yml` runs on Ubuntu 22.04 (x86_64), Ubuntu 24.04 ARM64, macOS 15 Intel (cross-building both Intel and Apple Silicon), and Windows Server 2022 (MSYS2 UCRT64). Pushing a tag such as `v1.2.0` builds the platform packages and publishes them as a GitHub Release:

- `HippoPlayer-<version>-linux-x86_64.AppImage`
- `HippoPlayer-<version>-linux-aarch64.AppImage`
- `HippoPlayer-<version>-macOS-arm64.dmg`
- `HippoPlayer-<version>-macOS-arm64.pkg`
- `HippoPlayer-<version>-macOS-x86_64.dmg`
- `HippoPlayer-<version>-macOS-x86_64.pkg`
- `HippoPlayer-<version>-windows-x64.zip`
- `HippoPlayer-<version>-windows-x64-setup.exe`
- `update-manifest.json` (used by the in-app update checker)

Manual `workflow_dispatch` runs upload the packages as workflow artifacts without creating a release. Use `targets=arm64-macos-26` to build the Apple Silicon DMG on a native macOS 26 runner when one is available.

The workflow caches compiled macOS support libraries, Linux/macOS projectM builds and preset packs, and the Windows preset pack. `ccache` reuses compiler output for Furnace and HippoPlayer on Linux and macOS. The macOS jobs download a pinned, checksum-verified universal ccache binary rather than building it through Homebrew. Windows builds directly with MSYS2 GCC. A manual `workflow_dispatch` run on `main` can warm the caches for later release tags. To check whether caching helped, compare the configure/build durations and cache steps for each platform; queue time is separate.

Windows packages are unsigned by default and trigger a SmartScreen warning on first download. To sign them, configure the repository secrets `WINDOWS_SIGNING_PFX_BASE64` (base64-encoded PFX certificate) and `WINDOWS_SIGNING_PFX_PASSWORD`. The Windows workflow decodes the certificate and signs the app, launcher and installer with Authenticode and a timestamp when those secrets are present.

Release notes are stored per version in `packaging/release-notes.md` (newest first). Before tagging a release, bump the version in `CMakeLists.txt`, `main.cpp`, `streaminfo.cpp` and the tag example in `BUILDING.md`, add a `## What's new in <version>` section containing only that release's changes, and push the tag:
```sh
git tag -a v1.2.0 -m 'HippoPlayer 1.2.0'
git push origin v1.2.0
```

The workflow extracts the matching release-notes section and fails if it is missing.

## Diagnosing projectM

HippoPlayer tries up to two alternate presets when a preset fails. If projectM cannot start or render, HippoPlayer opens the built-in visualiser for that session. Closing and reopening full-screen mode retries the selected engine.

To collect diagnostics, quit HippoPlayer, start it with `HIPPO_PROJECTM_DEBUG=1`, and open the projectM visualiser for a few seconds. `projectm.log` includes preset paths, graphics and library details, frame statistics and audio levels. The macOS diagnostic renderer limits resolution and frame rate to 1280×720 at about 30 fps. Unset the variable and restart for normal rendering.

| Platform | Default log directory |
|---|---|
| Linux | `~/.local/share/HippoPlayer/HippoPlayer/` |
| macOS | `~/Library/Application Support/HippoPlayer/HippoPlayer/` |
| Windows | `%LOCALAPPDATA%\HippoPlayer\HippoPlayer\` |
