# HippoPlayer

A desktop recreation of K-P Koljonen’s [HippoPlayer](https://github.com/koobo/HippoPlayer) for the Amiga, running on Linux (x86_64 and ARM64), macOS and Windows. Play classic tracker modules and modern audio files in the same compact player.

![HippoPlayer](assets/player.png)

Play MOD, XM, S3M, IT, Oktalyzer, OctaMED, C64 Sidplayer, DefleMask DMF, FamiTracker FTM, Furnace modules, MP3, Ogg Vorbis, AAC, FLAC, Opus and more. Search Modland, Radio Browser and curated country/genre playlists, Archive.org audio and local HVSC; stream directly from network shares, save smart playlists and Archive.org downloads, optionally scrobble to ListenBrainz or a compatible server, and watch tracker patterns, the brown-noise-weighted spectrum or the bundled projectM full-screen visualiser (with the built-in Amiga-style visualiser as fallback) as music plays.

**Codec credits:** modern audio formats (MP3, AAC/M4A, FLAC, Ogg Vorbis, Opus, WAV and others) are decoded by [Qt Multimedia](https://doc.qt.io/qt-6/qtmultimedia-index.html) using its [FFmpeg](https://ffmpeg.org/) backend. Tracker modules use [libopenmpt](https://lib.openmpt.org/), console chiptunes use [Game Music Emu](https://github.com/libgme/game-music-emu), SID tunes use [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) with reSIDfp (automatically falling back to lower-CPU reSID on slow hardware), and DMF/FTM/FUR files use the embedded [Furnace](https://github.com/tildearrow/furnace) engine. See [NOTICE.md](NOTICE.md) and the [guide’s credits](GUIDE.md#credits) for license details.

## Documentation

- **[User guide](GUIDE.md)** — installation, controls, playlists, shortcuts, supported formats and credits.
- **[Building and releasing](BUILDING.md)** — source builds, local installation, platform packaging and the GitHub release workflow.
- **[NOTICE.md](NOTICE.md)** — copyright and third-party license notices.

## Install

Prebuilt packages are attached to [GitHub Releases](https://github.com/Trez-zerT/hippoplayer-multiplatform/releases). Full instructions and troubleshooting are in the [user guide](GUIDE.md#download-and-install).

- **Linux x86_64:** download `HippoPlayer-<version>-linux-x86_64.AppImage`, make it executable and run it (`chmod +x …`). Requires glibc 2.35 or newer (Ubuntu 22.04+, Debian 12+, Fedora 36+). If FUSE 2 is unavailable, run it with `--appimage-extract-and-run`.
- **Linux ARM64 (Raspberry Pi 4/5):** download `HippoPlayer-<version>-linux-aarch64.AppImage` and run it as above. Requires a 64-bit OS with glibc 2.38 or newer (Raspberry Pi OS Trixie 64-bit or newer, Debian 13+, Ubuntu 24.04+).
- **macOS:** download `HippoPlayer-<version>-macOS-arm64.dmg` for Apple Silicon or `HippoPlayer-<version>-macOS-x86_64.dmg` for Intel. Requires macOS 14 or newer. Drag HippoPlayer to Applications. The unsigned build needs Gatekeeper approval on first launch; see [macOS installation](GUIDE.md#macos-dmg-unsigned).
- **Windows x86_64:** download `HippoPlayer-<version>-windows-x64.zip`, extract the whole folder and run `HippoPlayer.exe`. The portable folder has a root `HippoPlayer.exe` launcher with application files in `app/`, plugins in `plugins/`, assets/resources and licenses in their own folders.

## Quick start

Drop files or folders onto the player. Double-click a track to play it. Press **Space** to pause or resume.

- **Pr** opens preferences, including window scale, Windowshade and folder-divider colours.
- **Ctrl+S** opens online search for Modland, radio stations, Archive.org audio or a local HVSC collection.
- **1–4** toggle scope windows; **5** opens the full-screen demoscene visualiser; **P** loads and **W** saves playlists.
- Double-click a title bar to fold it into Windowshade.
- A folded corner means you can right-click the button for another action.

See the [user guide](GUIDE.md) for all controls, shortcuts and supported formats.

HippoPlayer is licensed under **GPL-2.0-or-later**; see [COPYING](COPYING) for the license and [NOTICE.md](NOTICE.md) for copyright and third-party notices.
