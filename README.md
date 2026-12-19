# HippoPlayer for Linux

A Linux recreation of K-P Koljonen’s [HippoPlayer](https://github.com/koobo/HippoPlayer) for the Amiga. Play classic tracker modules and modern audio files in the same compact player.

![HippoPlayer on Linux](assets/player.png)

Play MOD, XM, S3M, IT, DefleMask DMF, FamiTracker FTM, MP3, Ogg Vorbis, AAC, FLAC, Opus and more. Search Modland, save playlists and favourites, or watch tracker patterns scroll as the music plays.

## Build and run

You’ll need a C++20 compiler, CMake 3.21+, Qt 6.8+ (Widgets, Multimedia, Network, Concurrent and DBus), libarchive, zlib, libopenmpt and Game Music Emu. Install the development packages for these libraries. For SID playback, add libsidplayfp 2.x with reSIDfp. DefleMask `.dmf` and FamiTracker `.ftm` files stream through the bundled [Furnace](https://github.com/tildearrow/furnace) engine; no helper program is needed.

Clone with submodules, or fetch the Furnace engine and its two build dependencies:

```sh
git submodule update --init --depth 1 third_party/furnace
git -C third_party/furnace submodule update --init --depth 1 extern/fmt extern/adpcm
```

```sh
cmake -S . -B out -DCMAKE_BUILD_TYPE=Release
cmake --build out --parallel
./out/hippo
```

HippoPlayer is licensed under **GPL-2.0-or-later**; see [COPYING](COPYING) for the license and [NOTICE.md](NOTICE.md) for copyright and third-party notices.

## Getting started

Drop files or folders onto the player. Double-click a track to play it. Press **Space** to pause or resume.

- **Pr** opens preferences, including window scale.
- **Ctrl+S** searches Modland.
- **1–4** toggle visualisers.
- A folded corner means you can right-click the button for another action.

See the [user guide](GUIDE.md) for installation, shortcuts, supported formats and [credits](GUIDE.md#credits).
