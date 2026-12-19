# HippoPlayer user guide

An independent desktop recreation of K-P Koljonen's classic Amiga music player. The player and its auxiliary windows are ordinary application windows. Open **HippoPlayer** from the applications menu, run `hippo`, or pass files, folders, playlists or stream URLs on the command line.

## Using the player

Drop music onto the player. Double-click a row or press Enter to play it. A single click selects. Drag the title bar to move a window and the lower right corner to resize it. Hover over a control for help. The left slider adjusts volume. The seek slider and play-mode button appear when a track is loaded. The compact window defaults to 1× (264 × 143 logical pixels); use **Pr → Scale** for 1×, 1.5×, 2×, 3× or 4×. At 1.5× the player is 396 × 215 logical pixels before desktop scaling.

| Control | Action |
|---|---|
| Space / eject | Pause or resume / stop and unload |
| K / L | Previous / next track |
| Left / Right | Previous / next subsong; seek for single-song files |
| `,` / `.` | Seek back / forward 10 seconds. Right-click Forward to skip a minute |
| Play | Play the selected item; right-click to play a random track. O opens files |
| New / N | Replace the list and play; right-click New to clear |
| Add / A | Append files, or copy a selection from another view. Right-click to insert after the selection; Shift+Add adds a folder recursively |
| Del / D | Remove from the list, or go up a folder in the browser. Right-click in the main list to request moving a local file to Trash, or removing a divider and its section from the playlist |
| Prg | Load M3U, M3U8 or PLS; right-click to save M3U. P loads, W saves |
| M | Mark item, select destination, press M again to move. Right-click to add a playlist divider |
| S | Sort; right-click or F to find, Shift+F for next match |
| Pr / R | Preferences; right-click Pr to hide or restore the list |
| i / I | Information and sample names; scroll with the mouse wheel. Right-click for About |
| Shift+M | Cycle playlist, favourites, file browser and search results. Right-click the icon above the scrollbar to choose a view |
| Ctrl+F / right-click row | Toggle favourite; stores the active subsong |
| Ctrl+S or Ctrl+M | Search Modland by artist or title. Enter plays, A adds, Ctrl+G saves a local copy |
| Ctrl+U | Open an HTTP(S) audio stream |
| 1–4 | Toggle waveform, spectrum, pattern or channel meter windows |
| Ctrl+Q | Save settings and quit |

The folded upper-right corner on a button indicates a right-click action. Hover over it for details.

HippoPlayer remembers each window's position and restores it on the next launch when it is still on a connected screen. On Wayland desktops that provide XWayland, HippoPlayer uses the X11 backend automatically so window positions and the depth gadget work. Set `HIPPO_NATIVE_WAYLAND=1` to force native Wayland; there the compositor controls top-level positions and the depth gadget cannot lower windows, so it does nothing rather than minimize. `1`–`4` toggle the visualisers from any HippoPlayer window, including active scopes, preferences and information.

Internet radio streams show the current track title and station name in the player instead of the URL. Open **i** for station, genre, bitrate, codec and stream URL details. Streams without SHOUTcast/ICEcast metadata fall back to the hostname.

**Once** stops at the end of the list. **Loop** wraps, **Song** repeats the current song, **Rand** picks another item. Click the mode button to cycle, or right-click to cycle backwards. The first Modland search downloads an index (about 6 MB), cached for a week. Matching paths must contain all entered words; results are limited to 2,000. Played modules are cached under the Qt user cache directory.

## Build

Use CMake 3.21+, a C++20 toolchain, Qt 6.8+ (Widgets, Multimedia, Network, Concurrent, plus DBus on Linux), libarchive, zlib, libopenmpt and Game Music Emu development packages. libsidplayfp 2.x with reSIDfp is optional. Install Qt's FFmpeg multimedia backend for modern audio. On a Fedora development host the relevant packages include `gcc-c++ cmake qt6-qtbase-devel qt6-qtmultimedia-devel libarchive-devel zlib-devel libopenmpt-devel game-music-emu-devel libsidplayfp-devel`. DefleMask `.dmf` and FamiTracker `.ftm` playback comes from the embedded Furnace engine, built from `third_party/furnace`. Fetch it and its `extern/fmt` and `extern/adpcm` submodules before configuring; CMake applies `third_party/patches/furnace-engine-lib.patch` automatically.

```sh
git submodule update --init --depth 1 third_party/furnace
git -C third_party/furnace submodule update --init --depth 1 extern/fmt extern/adpcm
cmake -S . -B out -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build out --parallel
cmake --install out
```

The Furnace engine is a large part of the build; compiling it takes a few minutes on a typical machine. The project is licensed under GPL-2.0-or-later; see [COPYING](COPYING) and [NOTICE.md](NOTICE.md).

The current build targets Linux. Linux launcher and MPRIS integration are conditional; other platforms have not been tested.

## Compatibility

- Qt Multimedia: MP3, Ogg Vorbis, AAC/M4A, FLAC, Opus, WAV and other codecs provided by the system backend.
- libopenmpt: MOD, XM, S3M, IT, MED, X-Tracker DMF and other supported tracker formats, including Amiga-style `mod.name` filenames. PatternScope and per-channel meters use the module's playback state.
- DefleMask DMF: detected by file signature (raw or zlib-compressed) and played in real time by the embedded Furnace engine. Truncated zlib checksums and a missing byte inside sample data are repaired when the music data can be recovered. Seeking and waveform/spectrum scopes work; PatternScope is not available. Playback may differ slightly from DefleMask.
- FamiTracker FTM: FamiTracker and Dn-FamiTracker modules (raw or zlib-compressed signatures) stream in real time through the embedded Furnace engine. Files without a FamiTracker signature are rejected. Waveform/spectrum scopes and seeking work; PatternScope is not available.
- Game Music Emu: supported console formats including NSF, SPC, GBS and VGM. SID uses optional libsidplayfp. SID tunes have no automatic length detection or seeking; use Next or Eject.
- This release uses native file dialogs and a subset of the original preferences. It does not include the Amiga-only replay plugins, ARexx, MIDI synthesis, every online provider, or original binary program files. Exotic formats such as TFMX and AHX are not covered by the current replay engines.

## Credits

Transport bitmaps and layout adapted from [HippoPlayer 2.45](https://github.com/koobo/HippoPlayer/tree/v2.45). The button frames, view and resize icons and folded corners use [2.59's `puu016.s`](https://github.com/koobo/HippoPlayer/blob/v2.59/puu016.s). The idle artwork and launcher icon were decoded from `gfx/hip.raw` and `dist/HiP.info` in [HippoPlayer 2.67](https://github.com/koobo/HippoPlayer/tree/v2.67), using the Workbench palette. See [the original MIT notice](assets/LICENSE.md).

DefleMask `.dmf` and FamiTracker `.ftm` playback uses the [Furnace](https://github.com/tildearrow/furnace) headless engine by tildearrow and contributors, embedded via `third_party/furnace`. Furnace is licensed under GPL-2.0-or-later; see its license files in `share/licenses/hippo` or `third_party/furnace`. HippoPlayer's combined work is distributed under GPL-2.0-or-later; the original HippoPlayer assets/file left under `assets/` retain their MIT notice, and Topaz keeps its GPL plus font exception.

HippoPlayer's `topaz_text_attr` specifies `topaz.font` at size 8. This port uses the [TrueSchool A1200 bitmap release of Topaz](https://github.com/rewtnull/amigafonts), with one logical row per doubled scanline pair. Topaz © AmigaInc.; raw version © dMG/t!s^dS! See the [font credits](assets/Topaz-README.txt), [GPL](assets/GPL-2.0.txt) and [font exception](assets/Font-exception-2.0.txt).
