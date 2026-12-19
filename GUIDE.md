# HippoPlayer user guide

An independent desktop recreation of K-P Koljonen's classic Amiga music player, available for Linux, macOS and Windows. The player and its auxiliary windows are ordinary application windows. Open **HippoPlayer** from the applications menu, run `hippo`, or pass files, folders, playlists or stream URLs on the command line.

## Download and install

Prebuilt packages are published on [GitHub Releases](https://github.com/Trez-zerT/hippoplayer-multiplatform/releases) by the release workflow.

### Linux (AppImage)

Download `HippoPlayer-<version>-linux-x86_64.AppImage`, make it executable and run it:

```sh
chmod +x HippoPlayer-*-linux-x86_64.AppImage
./HippoPlayer-*-linux-x86_64.AppImage
```

The AppImage includes Qt and the codec libraries, so no installation is needed. It requires glibc 2.35 or newer (Ubuntu 22.04+, Debian 12+, Fedora 36+). AppImages normally mount through FUSE 2; if that is missing on your distribution (for example Ubuntu 24.04 without `libfuse2t64`), extract and run it instead:

```sh
./HippoPlayer-*-linux-x86_64.AppImage --appimage-extract-and-run
```

Integrating the AppImage with your desktop menu is optional; tools such as AppImageLauncher or Gear Lever can do that. `cmake --install out` still installs a normal `hippo` binary, launcher entry and icon on Linux.

### macOS (DMG, unsigned)

Download `HippoPlayer-<version>-macOS-arm64.dmg` for Apple Silicon or `HippoPlayer-<version>-macOS-x86_64.dmg` for Intel Macs. The build requires macOS 14 or newer. Open the DMG and drag **HippoPlayer** to **Applications**.

The macOS build is ad-hoc signed but not notarized with an Apple Developer ID, so Gatekeeper blocks the first launch with a message such as “Apple could not verify HippoPlayer is free of malware” or “HippoPlayer is damaged”. Right-click → **Open** is not a reliable bypass on current macOS versions. Instead, approve the app in System Settings or remove its download quarantine flag:

1. Try to open HippoPlayer once, then close the warning.
2. Open **System Settings → Privacy & Security**, scroll down to **Security**, and click **Open Anyway** next to HippoPlayer. Confirm with your password or Touch ID.
3. Open HippoPlayer again from Applications.
4. If macOS still refuses, remove the download quarantine flag in Terminal and open the app again:

   ```sh
   xattr -dr com.apple.quarantine /Applications/HippoPlayer.app
   open /Applications/HippoPlayer.app
   ```

   `xattr -cr /Applications/HippoPlayer.app` also works; it clears every extended attribute on the bundle rather than only the download quarantine flag. If you put HippoPlayer somewhere other than `/Applications`, adjust the path.

Only remove the quarantine flag for a DMG you downloaded from this repository's Releases page. To check the app bundle, `codesign --verify --deep --strict /Applications/HippoPlayer.app` should succeed even though it is only ad-hoc signed.

### Windows (portable ZIP)

Download `HippoPlayer-<version>-windows-x64.zip`, extract the whole archive to a folder you can write to, and run `HippoPlayer.exe`. Keep the DLLs, `qt.conf`, `platforms`, `multimedia`, `imageformats` and other plugin folders next to the executable; copy the whole folder if you move it. There is no installer. The first launch may show a Windows SmartScreen warning because the build is unsigned; use **More info → Run anyway** if you downloaded it from the Releases page.

## Using the player

Drop music onto the player. Double-click a row or press Enter to play it. A single click selects. Drag the title bar to move a window and the lower right corner to resize it. Hover over a control for help. The left slider adjusts volume. The seek slider and play-mode button appear when a track is loaded. The compact window defaults to 1× (264 × 143 logical pixels); use **Pr → Scale** for 1×, 1.5×, 2×, 3× or 4×. At 1.5× the player is 396 × 215 logical pixels before desktop scaling.

The overlapping-window gadget on the main title bar zooms the window to the available desktop area and back; double-clicking an empty part of the title bar does the same. The rear-window gadget at the far right sends that window behind other windows (on macOS it also deactivates HippoPlayer; clicking the window or its Dock icon brings it forward again).

In the Open dialogs for New, Add, Insert and Load program, you can highlight files, folders or a mixture of both and press **Open**. Selected folders are added recursively with all supported music inside them; double-click a folder to browse into it instead. Shift-clicking **Add** still opens the dedicated folder chooser. The Open dialogs reopen at the most recently viewed folder even if you cancel, and remember that location between runs; the built-in file browser does the same for the folder you last navigated to.

In the built-in file browser, **Add** on a real folder scans and appends its music in the background so a large directory does not freeze the window. The `[..]` entry only moves to the parent folder and is never imported by Add.

| Control | Action |
|---|---|
| Space / eject | Pause or resume / stop and unload |
| K / L | Previous / next track |
| Left / Right | Previous / next subsong; seek for single-song files |
| `,` / `.` | Seek back / forward 10 seconds. Right-click Forward to skip a minute |
| Play | Play the selected item; right-click to play a random track. O opens files |
| New / N | Replace the list and play; right-click New to clear |
| Add / A | Append files, or copy all selected tracks from another view. Right-click to insert after the selection; Shift+Add adds a folder recursively |
| Del / D | Remove all selected rows, or go up a folder in the browser. Ctrl+Del crops the main playlist to the selection; Ctrl+Shift+Del clears the main playlist. Right-click Del to request moving the cursor file to Trash, or removing a divider and its section |
| Prg | Load M3U, M3U8 or PLS; right-click to save M3U. P loads, W saves |
| M | Mark all selected rows, select the destination, press M again to move them as a block. Right-click to add a playlist divider |
| S | Sort by filename; right-click or F to find, Shift+F for next match |
| Pr / R | Preferences; right-click Pr to hide or restore the list |
| i / I | Information and sample names; scroll with the mouse wheel. Right-click for About |
| Shift+M | Cycle playlist, favourites, file browser and search results. Right-click the icon above the scrollbar (or right-click empty space in the list) for the list menu |
| Ctrl+F / right-click row | Toggle favourite; stores the active subsong |
| Ctrl+S or Ctrl+M | Search Modland by artist or title. Enter plays, A adds, Ctrl+G saves a local copy |
| Ctrl+U | Open an HTTP(S) audio stream |
| 1–4 | Toggle waveform, spectrum, pattern or channel meter windows |
| Ctrl+Q | Save settings and quit |

The folded upper-right corner on a button indicates a right-click action. Hover over it for details.

### Playlist selection and ordering

The playlist supports Winamp-style multi-selection across the main playlist, favourites and search results. The built-in file browser keeps single-row selection for folder navigation.

- **Click** selects one row. **Ctrl/Cmd+click** toggles one row without clearing the others. **Shift+click** selects a contiguous range from the anchor row.
- **Shift+Up/Down**, **Shift+Home/End** and **Shift+Page Up/Page Down** extend the selection from the anchor.
- **Ctrl+A** selects all rows, **Ctrl+I** inverts the selection, **Ctrl+Shift+A** selects none, and **Ctrl+Space** toggles the cursor row.
- **Up/Down**, **Home/End** and **Page Up/Page Down** move the cursor and collapse the selection to one row.
- **Delete**, **Backspace** and **D** remove every selected row (or go up a folder in the browser).
- **Ctrl+Delete** crops the main playlist to the selected rows; **Ctrl+Shift+Delete** clears the main playlist.
- The display line shows `<n> selected` while multiple rows are selected, and `<n> marked  M: move` while an M move is pending.

#### Moving selected tracks

- **Alt+Up** and **Alt+Down** move every selected row one slot up or down in sync. Selected rows keep their relative order, unselected rows keep theirs, and the selection follows the moved rows. For example, selecting rows 2, 5 and 7 in `A B C D E F G H I` and pressing **Alt+Down** gives `A C B D F E H G I`; pressing **Alt+Up** restores the original order. A contiguous block shifts together across the next unselected row. If any selected row would cross the start or end of the list, the whole move is skipped so the selection stays in sync.
- **Drag selected rows** up or down to move them together. A blue insertion line marks the drop position. Moving the pointer near the top or bottom edge auto-scrolls the list. The moved block stays selected and keeps its order; playback continues unaffected.
- **Marking with M** remains available: press **M** (or click the M button) to mark all selected rows, move the cursor to the destination row, then press **M** again to insert the marked rows as a contiguous block. Marked source rows show `M` in the left margin and the M button is highlighted while marking. For a single marked track the original single-item move is preserved. Right-clicking M still adds a playlist divider.
- Drag-and-drop of files or folders from the desktop still appends them normally; it is separate from row reordering.

#### List menu

Right-click the list-view icon above the scrollbar, or right-click empty space in the list, to open the list menu. Besides choosing the main list, favourites, file browser or search view, it offers:

- Select all, select none and invert selection.
- Move selected up/down.
- Remove selected, crop to selection, remove duplicate tracks and clear the playlist.
- Reverse order, randomize order and sort by filename.

Right-clicking a track row still toggles it as a favourite, including while multiple rows are selected.

HippoPlayer remembers each window's position and restores it on the next launch when it is still on a connected screen. On Wayland desktops that provide XWayland, HippoPlayer uses the X11 backend automatically so window positions and the depth gadget work. Set `HIPPO_NATIVE_WAYLAND=1` to force native Wayland; there the compositor controls top-level positions and the depth gadget cannot lower windows, so it does nothing rather than minimize. `1`–`4` toggle the visualisers from any HippoPlayer window, including active scopes, preferences and information.

Internet radio streams show the current track title and station name in the player instead of the URL. Open **i** for station, genre, bitrate, codec and stream URL details. Streams without SHOUTcast/ICEcast metadata fall back to the hostname.

**Once** stops at the end of the list. **Loop** wraps, **Song** repeats the current song, **Rand** picks another item. Click the mode button to cycle, or right-click to cycle backwards. The first Modland search downloads an index (about 6 MB), cached for a week. Matching paths must contain all entered words; results are limited to 2,000. Played modules are cached under the Qt user cache directory.

## Build

Use CMake 3.21+, a C++20 toolchain, Qt 6.8+ (Widgets, Multimedia, Network, Concurrent, plus DBus on Linux), libarchive, zlib, libopenmpt and Game Music Emu development packages. libsidplayfp 2.15+ or 3.x with reSIDfp is optional. Install Qt's FFmpeg multimedia backend for modern audio. On a Fedora development host the relevant packages include `gcc-c++ cmake qt6-qtbase-devel qt6-qtmultimedia-devel libarchive-devel zlib-devel libopenmpt-devel game-music-emu-devel libsidplayfp-devel`. DefleMask `.dmf` and FamiTracker `.ftm` playback comes from the embedded Furnace engine, built from `third_party/furnace`. Fetch it and its `extern/fmt` and `extern/adpcm` submodules before configuring; CMake applies `third_party/patches/furnace-engine-lib.patch` automatically.

```sh
git submodule update --init --depth 1 third_party/furnace
git -C third_party/furnace submodule update --init --depth 1 extern/fmt extern/adpcm
cmake -S . -B out -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build out --parallel
cmake --install out
```

The Furnace engine is a large part of the build; compiling it takes a few minutes on a typical machine. The project is licensed under GPL-2.0-or-later; see [COPYING](COPYING) and [NOTICE.md](NOTICE.md).

### Platform packaging

- **Linux AppImage:** build, then run `bash packaging/linux/build-appimage.sh`. It installs into a temporary AppDir, downloads pinned `linuxdeploy` and its Qt plugin if needed, bundles Qt and the non-system libraries, and writes `out/appimage/HippoPlayer-<version>-linux-x86_64.AppImage`. The script needs `curl`, `cmake` and `qmake` for the Qt installation being bundled; set `QMAKE` if `qmake` is not on `PATH`.
- **macOS DMG:** install Qt 6.8.3 with the Qt Online Installer (the macOS package is universal) and make its Qt root available as `QT_ROOT_DIR` (for example `<Qt install>/6.8.3/macos`). CMake and Ninja are included with the Xcode command-line tools or can be installed separately. Run `bash packaging/macos/build-deps.sh` to download and build static libarchive, libopenmpt and Game Music Emu plus a local shared libsidplayfp 2.16.1 for the current architecture with a macOS 14.0 deployment target. Then configure with `-G Ninja -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR;$PWD/build/macos-deps"`, build, and run `bash packaging/macos/package.sh`. The script runs `macdeployqt`, copies Qt, its plugins and FFmpeg into `HippoPlayer.app`, checks that no dylib points outside the bundle, ad-hoc signs it and builds the DMG. Building the support libraries from source avoids Homebrew, whose current Intel formula updates no longer ship macOS bottles. The resulting DMG targets macOS 14 or newer.
- **Windows portable ZIP:** build in an MSYS2 UCRT64 shell with `git zip mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-multimedia,qt6-multimedia-ffmpeg,libarchive,libopenmpt,libgme,libsidplayfp,zlib}`. Run `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$MINGW_PREFIX"`, `cmake --build build --parallel`, then `bash packaging/windows/package.sh`. The script runs `windeployqt`, copies the remaining UCRT64 DLLs and adds `qt.conf` so the folder runs without MSYS2 installed.

Linux also gets a `.desktop` launcher, icon and MPRIS media controls. macOS and Windows have their own window management; MPRIS is Linux-only, and system media-control integration is not yet available there. The GitHub release workflow runs on Ubuntu 22.04, macOS 15 (arm64 and Intel) and Windows Server 2022 (MSYS2 UCRT64). Pushing a tag such as `v1.0.4` publishes the AppImage, both DMGs and the ZIP in a GitHub Release.

## Compatibility

- Qt Multimedia: MP3, Ogg Vorbis, AAC/M4A, FLAC, Opus, WAV and other codecs provided by the system backend.
- libopenmpt: MOD, XM, S3M, IT, MED, OctaMED (`.med`, `.mmd0`–`.mmd3`), Oktalyzer (`.okt`, `.okta`, or any file beginning with `OKTASONG` regardless of extension), X-Tracker DMF and other supported tracker formats, including Amiga-style `mod.name` filenames. PatternScope and per-channel meters use the module's playback state.
- DefleMask DMF: detected by file signature (raw or zlib-compressed) and played in real time by the embedded Furnace engine. Truncated zlib checksums and a missing byte inside sample data are repaired when the music data can be recovered. Seeking and waveform/spectrum scopes work; PatternScope is not available. Playback may differ slightly from DefleMask.
- FamiTracker FTM: FamiTracker and Dn-FamiTracker modules (raw or zlib-compressed signatures) stream in real time through the embedded Furnace engine. Files without a FamiTracker signature are rejected. Waveform/spectrum scopes and seeking work; PatternScope is not available.
- Furnace modules: native `.fur` modules (raw or zlib-compressed) stream through the same embedded Furnace engine, including title, system, author, duration, seeking and waveform/spectrum scopes. PatternScope is not available.
- Game Music Emu: supported console formats including NSF, SPC, GBS and VGM. SID and RealSID files (`.sid`, `.rsid`) plus C64 Sidplayer and Stereo Sidplayer `.mus` modules use optional libsidplayfp; a Stereo Sidplayer `.mus` automatically loads its companion `.str` file when present. SID tunes have no automatic length detection or seeking; use Next or Eject. Other formats that use the `.mus` extension (such as Doom/DMX MUS, FAC SoundTracker or Karl Morton MUS) are not covered yet.
- This release uses native folder/save dialogs and a cross-platform Open dialog so files and folders can be selected together. It includes a subset of the original preferences and does not include the Amiga-only replay plugins, ARexx, MIDI synthesis, every online provider, or original binary program files. Exotic formats such as TFMX and AHX are not covered by the current replay engines.

## Credits

Modern audio formats — MP3, AAC/M4A, FLAC, Ogg Vorbis, Opus, WAV and the other codecs supported by the system backend — are decoded by [Qt Multimedia](https://doc.qt.io/qt-6/qtmultimedia-index.html) using its [FFmpeg](https://ffmpeg.org/) multimedia backend. Qt 6 is © The Qt Company and contributors and is distributed under the LGPLv3/GPLv3 with Qt's GPL exception and other licenses; FFmpeg is © the FFmpeg developers and is distributed under its LGPL/GPL license. Tracker module playback uses [libopenmpt](https://lib.openmpt.org/), © OpenMPT contributors, under the BSD 3-Clause license. Console chiptune playback uses [Game Music Emu](https://github.com/libgme/game-music-emu), © Game Music Emu contributors, under LGPL-2.1-or-later. SID playback uses [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) with reSIDfp, © libsidplayfp contributors, under GPL-2.0-or-later. The player's MP3, Ogg, AAC, FLAC and Opus support therefore comes from Qt Multimedia and FFmpeg; those projects are not part of HippoPlayer itself and keep their own copyrights and licenses. Modland archive indexing uses [libarchive](https://www.libarchive.org/) (BSD-2-Clause) and [zlib](https://zlib.net/) (zlib License).

Transport bitmaps and layout adapted from [HippoPlayer 2.45](https://github.com/koobo/HippoPlayer/tree/v2.45). The button frames, view and resize icons and folded corners use [2.59's `puu016.s`](https://github.com/koobo/HippoPlayer/blob/v2.59/puu016.s). The idle artwork and launcher icon were decoded from `gfx/hip.raw` and `dist/HiP.info` in [HippoPlayer 2.67](https://github.com/koobo/HippoPlayer/tree/v2.67), using the Workbench palette. See [the original MIT notice](assets/LICENSE.md).

DefleMask `.dmf` and FamiTracker `.ftm` playback uses the [Furnace](https://github.com/tildearrow/furnace) headless engine by tildearrow and contributors, embedded via `third_party/furnace`. Furnace is licensed under GPL-2.0-or-later; see its license files in `share/licenses/hippo` or `third_party/furnace`. HippoPlayer's combined work is distributed under GPL-2.0-or-later; the original HippoPlayer assets/file left under `assets/` retain their MIT notice, and Topaz keeps its GPL plus font exception.

HippoPlayer's `topaz_text_attr` specifies `topaz.font` at size 8. This port uses the [TrueSchool A1200 bitmap release of Topaz](https://github.com/rewtnull/amigafonts), with one logical row per doubled scanline pair. Topaz © AmigaInc.; raw version © dMG/t!s^dS! See the [font credits](assets/Topaz-README.txt), [GPL](assets/GPL-2.0.txt) and [font exception](assets/Font-exception-2.0.txt).
