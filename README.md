# HippoPlayer

A desktop recreation of K-P Koljonen’s [HippoPlayer](https://github.com/koobo/HippoPlayer) for the Amiga, running on Linux (x86_64 and ARM64), macOS and Windows. Play classic tracker modules and modern audio files in the same compact player.

Play MOD, XM, S3M, IT, Oktalyzer, OctaMED, C64 Sidplayer, DefleMask DMF, FamiTracker FTM, Furnace modules, MP3, Ogg Vorbis, AAC, FLAC, Opus and more.

## Screenshots

**Modern audio:** MP3, AAC and FLAC playback with the HippoScope waveform, Spectrum and Channel meters.

![HippoPlayer playing MP3, AAC and FLAC tracks with the HippoScope waveform, Spectrum and Channel meters](assets/hippoplayer-streams.png)

**Tracker modules:** MOD playback with PatternScope alongside HippoScope, Spectrum and Channel meters.

![HippoPlayer playing a MOD file with PatternScope alongside HippoScope, Spectrum and Channel meters](assets/hippoplayer-mods.png)

**C64 SID and HVSC:** browsing and playing High Voltage SID Collection tunes with HippoScope, Spectrum and Channel meters.

![HippoPlayer browsing HVSC and playing a SID tune with HippoScope, Spectrum and Channel meters](assets/hippoplayer-sids.png)

## Features

- **Streaming radio:** search Radio Browser or browse curated top, genre and country playlists, see live station and track metadata, and save stations as M3U playlists. Stream directly from URLs, M3U/PLS wrappers and mounted network shares.
- **Archive.org audio:** search Archive.org items, expand them into metadata-aware track lists, play them directly or save individual tracks with album folders and clean filenames.
- **Additional online sources:** search additional online audio and video catalogues from **Ctrl+S**, browse songs, albums and playlists with track previews, play cached tracks with next-track prefetch, and save tracks into album folders with clean metadata-based names.
- **Modland and HVSC:** search and download tracker modules, SID tunes, chiptunes and Furnace modules, including complete Stereo Sidplayer pairs, or browse a local High Voltage SID Collection with STIL and Songlengths.
- **Scrobbling:** optionally send Now Playing updates and listens to ListenBrainz or a compatible API server from **Preferences → Scrobble**.
- **Retro visualizers:** the built-in Amiga-style full-screen engine renders Copper Bars, Vertical Bars, Plasma, Checker Floor, Rotozoomer and Starfield, plus the seasonal Snowscape in December. Effects react to bass, midrange and treble, with five curated palettes and a regenerable **Random** palette.
- **projectM visualizers:** bundled projectM 4 with the classic MilkDrop preset and texture packs, selectable/random preset cycling and automatic fallback to the built-in visualizer. Press **T** or **A** to show the playing track, **I** for the effect/preset name and **X** to toggle automatic cycling.
- **Playlist tools:** multi-selection, drag reordering, non-blocking folder dividers, album/disc dividers, disc/track-order defaults inside folders, favourites, multi-key sorting (filename, folder, album, album year, artist, modified time, both directions) and configurable row formatting with `{title}`, `{artist}`, `{album}`, `{track}`, `{disc}`, `{year}`, `{filename}`, `{ext}` and `{folder}` fields.

## Documentation

- **[Installation](INSTALL.md)** — downloads and setup for Linux, macOS and Windows.
- **[User guide](GUIDE.md)** — playback, playlists, search and visualiser controls.
- **[Supported formats](FORMATS.md)** — playback compatibility and optional local decoders.
- **[Building and releasing](BUILDING.md)** — source builds, packaging, releases and projectM diagnostics.
- **[NOTICE.md](NOTICE.md)** — copyright and third-party license notices.

## Install

Get the package for your system from [GitHub Releases](https://github.com/Trez-zerT/hippoplayer-multiplatform/releases), then follow the [installation instructions](INSTALL.md). On Linux, Gear Lever is recommended for installation and automatic updates.

## Quick start

Drop files or folders onto the player. Double-click a track to play it. Press **Space** to pause or resume.

- **Pr** opens preferences, including window scale, Windowshade and folder-divider colour and depth.
- **Ctrl+S** opens online search for Modland, radio stations, Archive.org audio, additional online sources or a local HVSC collection.
- **1–4** toggle scopes; **5** opens the full-screen visualiser, where **Tab** switches engines and **Left/Right** change effects or presets.
- **?** beside playback mode opens the keyboard shortcut overview.
- Double-click a title bar to fold it into Windowshade.
- A folded corner means you can right-click the button for another action.

See the [user guide](GUIDE.md) for more ways to use HippoPlayer.

Hippoplayer-multiplatform is licensed under **GPL-2.0-or-later**; see [COPYING](COPYING) for the license and [NOTICE.md](NOTICE.md) for copyright and third-party notices.
