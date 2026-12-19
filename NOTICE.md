# HippoPlayer — Notices

HippoPlayer is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 2 of the License, or (at your option) any later version.

HippoPlayer is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Original HippoPlayer artwork and code adapted from K-P Koljonen's HippoPlayer remain under their MIT notice (`assets/LICENSE.md`). The embedded Furnace engine and bundled libraries retain their respective licenses (`third_party/furnace/LICENSE*` and subdirectories). The Topaz bitmap font keeps its GPL font exception (`assets/Font-exception-2.0.txt`).

The full text of the GNU General Public License version 2 is in [COPYING](COPYING).

## Original HippoPlayer material

Transport bitmaps, layout and the original Hippo artwork are adapted from K-P Koljonen's HippoPlayer and remain under the MIT License in [assets/LICENSE.md](assets/LICENSE.md). The original copyright notice is retained there.

## Topaz font

The A1200 Topaz bitmap font is © AmigaInc.; the raw conversion is © dMG/t!s^dS! from the TrueSchool amigafonts collection. It is under GPL-2.0 with the font exception. See [assets/Topaz-README.txt](assets/Topaz-README.txt), [assets/Font-exception-2.0.txt](assets/Font-exception-2.0.txt) and [assets/GPL-2.0.txt](assets/GPL-2.0.txt).

## Furnace

DefleMask DMF and FamiTracker FTM playback uses the embedded Furnace engine, Copyright © tildearrow and contributors, under GPL-2.0-or-later. Its license files are [third_party/furnace/LICENSE](third_party/furnace/LICENSE), [LICENSE.GPLv2](third_party/furnace/LICENSE.GPLv2) and [LICENSE.GPLv3](third_party/furnace/LICENSE.GPLv3). Furnace includes the fmt library (MIT), {fmt} contributors, FFTW (GPL-2.0-or-later), klattsch and other emulation cores; their license texts are in the respective directories under `third_party/furnace/extern/`.

## Libraries linked from the system

Qt 6, libarchive, zlib, libopenmpt, Game Music Emu, FFmpeg (through Qt Multimedia) and optionally libsidplayfp are linked at build time and keep their own licenses. Release packages bundle their runtime libraries alongside HippoPlayer; the corresponding license texts are available from those projects. The embedded Furnace engine is built from the bundled submodule and its sources are part of this repository.
