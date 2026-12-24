# HippoPlayer

A desktop recreation of K-P Koljonen’s [HippoPlayer](https://github.com/koobo/HippoPlayer) for the Amiga, running on Linux (x86_64 and ARM64), macOS and Windows. Play classic tracker modules and modern audio files in the same compact player.

![HippoPlayer](assets/player.png)

Play MOD, XM, S3M, IT, Oktalyzer, OctaMED, C64 Sidplayer, DefleMask DMF, FamiTracker FTM, Furnace modules, MP3, Ogg Vorbis, AAC, FLAC, Opus and more.

## Features

- **Streaming radio:** search Radio Browser or browse curated top, genre and country playlists, see live station and track metadata, and save stations as M3U playlists. Stream directly from URLs, M3U/PLS wrappers and mounted network shares.
- **Archive.org audio:** search Archive.org items, expand them into metadata-aware track lists, play them directly or save individual tracks with album folders and clean filenames.
- **Modland and HVSC:** search and download tracker modules, SID tunes, chiptunes and Furnace modules, including complete Stereo Sidplayer pairs, or browse a local High Voltage SID Collection with STIL and Songlengths.
- **Scrobbling:** optionally send Now Playing updates and listens to ListenBrainz or a compatible API server from **Preferences → Scrobble**.
- **Retro visualizers:** the built-in Amiga-style full-screen engine renders Copper Bars, Vertical Bars, Plasma, Checker Floor, Rotozoomer and Starfield, plus the seasonal Snowscape in December. Effects react to bass, midrange and treble, with five curated palettes and a regenerable **Random** palette.
- **projectM visualizers:** bundled projectM 4 with the classic MilkDrop preset and texture packs, selectable/random preset cycling and automatic fallback to the built-in visualizer. Press **T** or **A** to show the playing track, **I** for the effect/preset name and **X** to toggle automatic cycling.
- **Playlist tools:** multi-selection, drag reordering, folder dividers, favourites, smart sorting and configurable row formatting with `{title}`, `{artist}`, `{album}`, `{filename}`, `{ext}` and `{folder}` fields.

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

- **Pr** opens preferences, including window scale, Windowshade and folder-divider colour and depth.
- **Ctrl+S** opens online search for Modland, radio stations, Archive.org audio or a local HVSC collection.
- **1–4** toggle scopes; **5** opens the full-screen visualiser, where **Tab** switches engines and **Left/Right** change effects or presets.
- **?** beside playback mode opens the keyboard shortcut overview.
- Double-click a title bar to fold it into Windowshade.
- A folded corner means you can right-click the button for another action.

See the [user guide](GUIDE.md) for all controls, shortcuts and supported formats.

HippoPlayer is licensed under **GPL-2.0-or-later**; see [COPYING](COPYING) for the license and [NOTICE.md](NOTICE.md) for copyright and third-party notices.
