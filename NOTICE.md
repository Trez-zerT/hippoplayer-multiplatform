# HippoPlayer — Notices

HippoPlayer is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 2 of the License, or (at your option) any later version.

HippoPlayer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Original HippoPlayer artwork and code adapted from K-P Koljonen's HippoPlayer remain under their MIT notice (`assets/LICENSE.md`). The embedded Furnace engine and bundled libraries retain their respective licenses (`third_party/furnace/LICENSE*` and subdirectories). The Topaz bitmap font keeps its GPL font exception (`assets/Font-exception-2.0.txt`).

The full text of the GNU General Public License version 2 is in [COPYING](COPYING).

## Original HippoPlayer material

Transport bitmaps, layout and the original Hippo artwork are adapted from K-P Koljonen's HippoPlayer and remain under the MIT License in [assets/LICENSE.md](assets/LICENSE.md). The original copyright notice is retained there.

The transport and layout references are from [HippoPlayer 2.45](https://github.com/koobo/HippoPlayer/tree/v2.45). Button frames, view and resize icons, and folded corners reference [2.59's `puu016.s`](https://github.com/koobo/HippoPlayer/blob/v2.59/puu016.s). The idle artwork and launcher icon use `gfx/hip.raw` and `dist/HiP.info` from [HippoPlayer 2.67](https://github.com/koobo/HippoPlayer/tree/v2.67) with the Workbench palette.

## Topaz font

The A1200 Topaz bitmap font is © AmigaInc.; the raw conversion is © dMG/t!s^dS! from the TrueSchool amigafonts collection. It is under GPL-2.0 with the font exception. See [assets/Topaz-README.txt](assets/Topaz-README.txt), [assets/Font-exception-2.0.txt](assets/Font-exception-2.0.txt) and [assets/GPL-2.0.txt](assets/GPL-2.0.txt).

## Experimental local playback options

Optional MSX playback uses [libkss](https://github.com/digital-sound-antiques/libkss)
and its chip emulators by Mitsutaka Okazaki and contributors. The
[driver binaries](https://github.com/digital-sound-antiques/kss-drivers) have
separate terms. FAC SoundTracker playback uses an external FAC music routine
© 1990–1991 FAC. Format references: [mus2kss](https://github.com/niekvlessert/mus2kss)
and [FST-Web](https://github.com/hrubix/FST-Web).
Optional DMX playback uses [libADLMIDI](https://github.com/Wohlstand/libADLMIDI)
by Wohlstand and contributors (GPL-3.0-or-later; individual components retain
their own licenses). See BUILDING.md for these local build options.

## Furnace

DefleMask DMF and FamiTracker FTM playback uses the embedded Furnace engine, Copyright © tildearrow and contributors, under GPL-2.0-or-later. Its license files are [third_party/furnace/LICENSE](third_party/furnace/LICENSE), [LICENSE.GPLv2](third_party/furnace/LICENSE.GPLv2) and [LICENSE.GPLv3](third_party/furnace/LICENSE.GPLv3). Furnace includes the fmt library (MIT), {fmt} contributors, FFTW (GPL-2.0-or-later), klattsch and other emulation cores; their license texts are in the respective directories under `third_party/furnace/extern/`.

## Modern audio formats: Qt Multimedia and FFmpeg

MP3, AAC/M4A, FLAC, Ogg Vorbis, Opus, WAV and the other modern audio formats supported by HippoPlayer are decoded by Qt Multimedia and its FFmpeg multimedia backend. Qt 6 is Copyright © The Qt Company and contributors and is available under the LGPLv3/GPLv3 with Qt's GPL exception and other licenses; see [qt.io/licensing](https://www.qt.io/licensing/). FFmpeg is Copyright © the FFmpeg developers and is available under its LGPL/GPL licenses; see [ffmpeg.org/legal.html](https://ffmpeg.org/legal.html). Release packages bundle Qt and FFmpeg runtime libraries, including the FFmpeg codec libraries shipped with Qt Multimedia. These components are separate works and retain their own copyrights and licenses.

## Tracker modules: libopenmpt

MOD, XM, S3M, IT, MED and X-Tracker DMF playback uses [libopenmpt](https://lib.openmpt.org/), Copyright © OpenMPT contributors, under the BSD 3-Clause license. Linux and Windows release packages link the system/MSYS2 libopenmpt shared library; the macOS package links a static build of the upstream release.

## Console chiptunes: Game Music Emu

NSF, NSFE, SPC, GBS, VGM, AY, SAP, KSS, GYM and HES playback uses [Game Music Emu](https://github.com/libgme/game-music-emu), Copyright © Game Music Emu contributors, under the GNU Lesser General Public License v2.1 or later.

## SID playback: libsidplayfp, reSIDfp and reSID

SID playback uses [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) with its reSIDfp emulation engine, automatically falling back to the lower-CPU reSID fast emulation on slower hardware when available, Copyright © libsidplayfp contributors, under the GNU General Public License v2.0 or later. SID playback is optional at build time and is included in the release packages.

## Full-screen projectM visualiser

The bundled full-screen MilkDrop visualiser uses [libprojectM](https://github.com/projectM-visualizer/projectm) 4, Copyright © projectM contributors, under the GNU Lesser General Public License v2.1 or later. Its license texts are [assets/projectM-LICENSE.txt](assets/projectM-LICENSE.txt) and [assets/projectM-COPYING.txt](assets/projectM-COPYING.txt). Release packages also include the projectM classic preset collection and MilkDrop texture pack from the projectM Visualizer project; individual presets and textures retain the terms stated in those packs.

## Archive and compression support

Modland catalogue indexing uses [libarchive](https://www.libarchive.org/), Copyright © libarchive contributors, under the BSD 2-Clause license, and [zlib](https://zlib.net/), Copyright © zlib contributors, under the zlib License.

## Online data sources

Radio search uses the public-domain [Radio Browser](https://www.radio-browser.info) directory. Curated country, genre and top radio playlists are provided by [72FM radio-playlists](https://github.com/AlonDrilich/radio-playlists) under CC0 1.0; station names, logos and streams belong to their respective stations. Archive.org search, item metadata and streamed recordings are provided by [Internet Archive](https://archive.org/) under their own terms. The [High Voltage SID Collection](https://hvsc.c64.org/) is freeware and is accessed only when the user selects an existing local copy.

Online media search, playback and saving use [yt-dlp](https://github.com/yt-dlp/yt-dlp) and the [yt-dlp nightly builds](https://github.com/yt-dlp/yt-dlp-nightly-builds), together with the [QuickJS-NG](https://github.com/quickjs-ng/quickjs) JavaScript runtime. Release packages do not bundle these programs; HippoPlayer downloads the official releases into its app data folder at runtime after verifying their published checksums. yt-dlp is Unlicense/GPL-3.0+ (official binaries include GPL-3.0+ components); QuickJS-NG is MIT-licensed. Content and services remain subject to their respective terms and the rights of their uploaders.

## Bundled libraries

Qt 6, FFmpeg, libarchive, zlib, libopenmpt, Game Music Emu, libsidplayfp and libprojectM are linked at build time and keep their own licenses. Release packages bundle their runtime libraries alongside HippoPlayer; the corresponding license texts are available from those projects. The embedded Furnace engine is built from the bundled submodule and its sources are part of this repository.
