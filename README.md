# HippoPlayer

A desktop recreation of K-P Koljonen’s [HippoPlayer](https://github.com/koobo/HippoPlayer) for the Amiga, running on Linux, macOS and Windows. Play classic tracker modules and modern audio files in the same compact player.

![HippoPlayer](assets/player.png)

Play MOD, XM, S3M, IT, Oktalyzer, OctaMED, C64 Sidplayer, DefleMask DMF, FamiTracker FTM, Furnace modules, MP3, Ogg Vorbis, AAC, FLAC, Opus and more. Search Modland, save playlists and favourites, or watch tracker patterns scroll as the music plays.

**Codec credits:** modern audio formats (MP3, AAC/M4A, FLAC, Ogg Vorbis, Opus, WAV and others) are decoded by [Qt Multimedia](https://doc.qt.io/qt-6/qtmultimedia-index.html) using its [FFmpeg](https://ffmpeg.org/) backend. Tracker modules use [libopenmpt](https://lib.openmpt.org/), console chiptunes use [Game Music Emu](https://github.com/libgme/game-music-emu), SID tunes use [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) with reSIDfp, and DMF/FTM files use the embedded [Furnace](https://github.com/tildearrow/furnace) engine. See [NOTICE.md](NOTICE.md) and the [guide’s credits](GUIDE.md#credits) for license details.

## Download

Prebuilt packages are attached to [GitHub Releases](https://github.com/Trez-zerT/hippoplayer-multiplatform/releases):

- **Linux x86_64:** `HippoPlayer-*-linux-x86_64.AppImage` — make it executable and run it. If FUSE 2 is unavailable, run it with `--appimage-extract-and-run`. Requires glibc 2.35 or newer (Ubuntu 22.04+, Debian 12+, Fedora 36+).
- **macOS:** `HippoPlayer-*-macOS-arm64.dmg` for Apple Silicon or `HippoPlayer-*-macOS-x86_64.dmg` for Intel. Requires macOS 14 or newer. Drag HippoPlayer to Applications.
- **Windows x86_64:** `HippoPlayer-*-windows-x64.zip` — extract the whole folder and run `HippoPlayer.exe`. Keep the DLLs and plugin folders beside the executable.

### macOS first launch (unsigned build)

The macOS package is ad-hoc signed but not notarized with an Apple Developer ID. Gatekeeper will block the first launch, and right-click → **Open** is not a reliable bypass on current macOS versions.

1. Try to open HippoPlayer once and dismiss the warning.
2. Open **System Settings → Privacy & Security**, scroll to **Security**, and click **Open Anyway** next to HippoPlayer. Confirm with your password or Touch ID, then open the app again.
3. If it still will not launch, clear the quarantine flag and open it again:

   ```sh
   xattr -dr com.apple.quarantine /Applications/HippoPlayer.app
   open /Applications/HippoPlayer.app
   ```

   `xattr -cr /Applications/HippoPlayer.app` is an equivalent alternative that clears all extended attributes on the app bundle.

Only do this for a DMG downloaded from this repository’s Releases page. See the [user guide](GUIDE.md#download-and-install) for details.

## Build and run

You’ll need a C++20 compiler, CMake 3.21+, Qt 6.8+ (Widgets, Multimedia, Network, Concurrent and, on Linux, DBus), libarchive, zlib, libopenmpt and Game Music Emu. Install the development packages for these libraries. For SID playback, add libsidplayfp 2.15+ or 3.x with reSIDfp. Install Qt’s FFmpeg multimedia backend for modern audio. DefleMask `.dmf` and FamiTracker `.ftm` files stream through the bundled [Furnace](https://github.com/tildearrow/furnace) engine; no helper program is needed.

Clone with submodules, or fetch the Furnace engine and its two build dependencies:

```sh
git submodule update --init --depth 1 third_party/furnace
git -C third_party/furnace submodule update --init --depth 1 extern/fmt extern/adpcm
```

Linux and other Unix-like systems:

```sh
cmake -S . -B out -DCMAKE_BUILD_TYPE=Release
cmake --build out --parallel
./out/hippo
```

On Fedora the development packages are `gcc-c++ cmake qt6-qtbase-devel qt6-qtmultimedia-devel libarchive-devel zlib-devel libopenmpt-devel game-music-emu-devel libsidplayfp-devel`. On Debian/Ubuntu use the equivalent `-dev` packages and Qt 6.8 or newer.

Packaging scripts for the release artifacts are in `packaging/`:

- Linux AppImage: `bash packaging/linux/build-appimage.sh` after building (requires linuxdeploy, downloaded automatically by the script).
- macOS DMG: install Qt 6.8.3 with the Qt Online Installer (or set `QT_ROOT_DIR` to an equivalent Qt installation), run `bash packaging/macos/build-deps.sh` to build libarchive, libopenmpt, Game Music Emu and libsidplayfp for the current architecture, build with `-G Ninja -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR;$PWD/build/macos-deps"`, then run `bash packaging/macos/package.sh`.
- Windows ZIP: build in an MSYS2 UCRT64 shell with `mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-multimedia,qt6-multimedia-ffmpeg,libarchive,libopenmpt,libgme,libsidplayfp,zlib}`, then run `bash packaging/windows/package.sh`.

Pushing a `v*` tag runs `.github/workflows/release.yml`, builds all four packages on native runners and publishes them as a GitHub Release. Manual workflow runs upload the packages as workflow artifacts without creating a release.

HippoPlayer is licensed under **GPL-2.0-or-later**; see [COPYING](COPYING) for the license and [NOTICE.md](NOTICE.md) for copyright and third-party notices.

## Getting started

Drop files or folders onto the player. Double-click a track to play it. Press **Space** to pause or resume.

- **Pr** opens preferences, including window scale.
- **Ctrl+S** searches Modland.
- **1–4** toggle visualisers.
- A folded corner means you can right-click the button for another action.

See the [user guide](GUIDE.md) for installation, shortcuts, supported formats and [credits](GUIDE.md#credits).
