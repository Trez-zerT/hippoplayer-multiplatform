# HippoPlayer user guide

An independent desktop recreation of K-P Koljonen's classic Amiga music player, available for Linux (x86_64 and ARM64), macOS and Windows. The player and its auxiliary windows are ordinary application windows. Open **HippoPlayer** from the applications menu, run `hippo`, or pass files, folders, playlists or stream URLs on the command line.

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

For **Raspberry Pi 4 or Pi 5** (and other ARM64 Linux systems), download `HippoPlayer-<version>-linux-aarch64.AppImage` instead. It requires a 64-bit operating system with glibc 2.38 or newer, such as 64-bit Raspberry Pi OS Trixie or newer, Debian 13+, or Ubuntu 24.04+. The AppImage is self-contained and works the same way; if FUSE 2 is unavailable, use `--appimage-extract-and-run`.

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

By default, song list rows show concise **Title [Artist]** labels from embedded tags, playlist metadata or Archive.org metadata, falling back to the filename when no title is available. Metadata is read lazily in the background for visible rows; album information is still used for album sorting, Information view and the folded title bar. SID headers map author to Artist and released to Album, and Game Music Emu tunes map author to Artist and game to Album. Filename sorting and Find use filenames.

The overlapping-window gadget on the main title bar zooms the window to the available desktop area and back; double-clicking an empty part of the title bar does the same. The rear-window gadget at the far right sends that window behind other windows (on macOS it also deactivates HippoPlayer; clicking the window or its Dock icon brings it forward again).

In the Open dialogs for New, Add, Insert and Load program, you can highlight files, folders or a mixture of both and press **Open**. Selected folders are added recursively with all supported music inside them; double-click a folder to browse into it instead. Shift-clicking **Add** still opens the dedicated folder chooser. On macOS the native Open panel is used, so external volumes under `/Volumes` and mounted cloud storage are available in the sidebar while mixed file and folder selection still works. On Linux and Windows the custom cross-platform Open dialog is used. The Open dialogs reopen at the most recently viewed folder even if you cancel, and remember that location between runs; the built-in file browser does the same for the folder you last navigated to.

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
| Ctrl+S or Ctrl+M | Search online: Modland, Radio, Archive.org audio or a local HVSC collection |
| Ctrl+U | Open an HTTP(S) audio stream |
| 1–4 | Toggle waveform, spectrum, pattern or channel meter windows |
| 5 | Toggle the full-screen visualiser; press 5 or Esc again to exit. Left/Right, Page Up/Down, `[`/`]` or N/P cycle effects/presets; R chooses a random projectM preset; Space pauses. **T** or **A** shows the playing track for five seconds even with Overlay set to Off. Press T or A again to hide it. A track change restarts the timer; Always keeps the label visible. I temporarily shows the current built-in effect name or projectM preset name; C swaps the built-in palette theme for the current session; L locks the currently displayed built-in Auto effect or projectM preset. The mouse cursor is hidden while the visualiser is open |
| Double-click title bar | Fold the window into its title bar, or unfold it (Windowshade) |
| Ctrl+Q | Save settings and quit |

The folded upper-right corner on a button indicates a right-click action. Hover over it for details.

Imported M3U, M3U8 and PLS playlists retain entry metadata: `#EXTINF` titles, `#EXTART`/`#EXTALB`, quoted attributes such as `group-title`, `Artist - Title` entries and PLS `TitleN`/`ArtistN`/`AlbumN` fields. Archive.org download entries are resolved asynchronously through the item metadata endpoint, and embedded tags from remote audio files update the playing row and Information view when available. Live radio stations continue to use their current-stream metadata.

### Preferences

**Pr** opens the Preferences window. The first row contains **General**, **SID** and **Modland**. The second row contains **List**, **Visualizer** and **Scrobble**. **Save** and **Close** are shared across all tabs. Settings take effect immediately where possible; **Save** stores them and closes the window.

- **General** holds pixel scale, Amiga/Paula resampling (**Paula: On/Off**), playlist restore, visualiser toggles, Open URL, Browse, playback mode and **Windowshade: On/Off**. Windowshade is on by default: double-clicking the title bar of the main window or any child window folds it to the title bar, and double-clicking again restores its previous height. While the main player is folded, its title bar shows the current track, artist and album clipped to the available width alongside a compact playback counter; unfold the window to see the full player. Disabling Windowshade unfolds any folded windows and returns title-bar double-click to its previous behavior; the Zoom gadget still maximizes the main window.
- **SID** lets you override header information and emulation settings for SID tunes: **SID chip** (Auto / 6581 / 8580), **C64 model** (Auto / PAL / NTSC / Old NTSC / Drean / PAL-M), **SID engine** (Auto / reSIDfp / reSID fast), **8580 boost** and **SID filter**. These settings apply on the next SID load. The three status lines underneath show what the file header reports and what is actually in use, including whether the CPU auto-fallback selected reSID fast.
- **Modland** has format filters for **Trackers**, **SID**, **Chiptunes** and **DMF/FTM/FUR** modules, plus **Search online** and **Save selection** buttons. The filters apply to Modland searches; changing them while search results are displayed refreshes the results from the cached catalogue. **Save selection** stores the selected Modland result on disk (also **Ctrl+G**).
- **List** selects the colour used for automatically created folder dividers: **Default** (grey/black), **Blue**, **Black** or **White**, using the Amiga system palette. The preference applies to future folder scans; existing dividers keep their colour.
- **Visualizer** selects the default full-screen visualiser (**projectM** is the default; **Built-in** is the fallback and manual alternative), the built-in effect (**Auto**, Copper bars, Vertical bars, Plasma, Checker floor, Rotozoomer, Starfield and, in December, Snowscape), the default projectM preset (**Random** or a chosen `.milk`/`.prjm` preset; right-click resets to Random), the seconds between automatic effect/preset changes (5–300 s), and now-playing overlay behaviour (**On change**, **Always** or **Off**). The six year-round built-in effects draw an indexed low-resolution framebuffer whose height follows the display aspect ratio, with a small 12-bit RGB palette, stepped colour ramps, palette cycling, occasional gentle hue cycling and no dithering, then scale it nearest-neighbour to fill the screen. Each launch picks one of five curated colour themes (Copper, Ice, Sunset, Emerald or Violet Dusk) shared by the built-in effects. Its bars follow the same logarithmic FFT frequency bands as the Spectrum scope. The plasma drifts slowly like lava-lamp blobs while its colours and brightness pulse gently with the music. Checker Floor uses a 640-pixel-wide frame with drifting layers of stars. Rotozoomer moves across a tiled relief pattern, reversing direction and varying the zoom. The starfield adds a striped horizon sun, bass-driven warp surges and pulsing horizon/grid lights while keeping the floor's steady travel speed. Built-in effects use smoothed audio envelopes so they react to bass, mids and treble without becoming erratic. The initial animation phase varies on each launch. The first 350 ms of audible music influences timing and bar width. Copper Bars orbit two invisible horizontal cylinders, growing thicker as they approach. Two slimmer bars circle the inner cylinder in the opposite direction, speeding up with the beat and easing back in quiet passages. They stay separated in depth even when they overlap on screen. The projectM engine ships with the bundled classic MilkDrop/projectM preset and texture collection, starts from the chosen default preset and remembers manually cycled presets as the new default. If projectM cannot start, HippoPlayer automatically falls back to the built-in visualiser. The overlay shows **Artist - Track - Album** (available fields only) when the track changes; effect/preset names are not shown normally, but pressing **I** temporarily shows the current built-in effect and palette theme name or projectM preset name, **C** cycles through the five built-in palette themes for the current session, and **L** locks the effect/preset currently playing instead of letting it change automatically.

**Snowscape** appears in the built-in effect list and in automatic and manual cycling only in December (local time). Look for Santa and his reindeer flying over the village, snowmen and a snowball fight. The children vary their throws. Occasionally a fast shot sends one tumbling into the snow while the other laughs, then they get up and play on. Santa passes occasionally, sometimes as a small silhouette crossing the moon. Music affects the sleigh speed, moon glow, the speed and direction of blowing snow, tree lights and snowball timing. The scene uses a fixed Winter palette. A saved Snowscape preference behaves as Auto outside December.

### Playlist row format

Choose **Preferences → List → Format**. Pick a preset or type a template, click field buttons to insert them, and check the live preview. **Restore Defaults** returns to `{title} [{artist}]`. **OK** applies the change, **Cancel** discards your edit, and **Save** in Preferences stores the setting.

| Template | Example |
| --- | --- |
| `{title}` | Starlight |
| `{artist} - {title}` | Echo - Starlight |
| `{title} - [{artist}] ({album})` | Starlight - [Echo] (Orbit) |
| `{folder}/{filename}` | Orbit/01.mod |

Field names ignore case. `{ext}` gives the extension without a dot. Missing titles fall back to the original filename or stream address. Missing fields lose empty brackets and redundant separators; a completely empty row falls back to the filename. Unknown fields remain literal. Formatting affects track rows in playlists, favourites and search results. The browser, dividers, sorting, Find, exports, visualizer overlay and scrobbling keep their own behaviour.

### Scrobbling

**Pr → Scrobble** can send your listening history to [ListenBrainz](https://listenbrainz.org/) or one compatible server. It is off by default.

1. Leave **URL** at `https://api.listenbrainz.org` or enter your server's ListenBrainz API base URL, including any path prefix (for example `https://music.example.org/apis/listenbrainz`). HippoPlayer adds `/1/validate-token` and `/1/submit-listens`. Changing the server clears the token. Use HTTPS to protect it in transit.
2. Choose **Set token** and paste your [personal ListenBrainz token](https://listenbrainz.org/settings/) or the token issued by your own server. **Test connection** checks it without submitting a listen. Some compatible servers support submissions but not token validation.
3. Switch **Scrobbling** on. **Remember: No** keeps the token in memory for this session only. **Remember: Yes** stores it unencrypted in your local HippoPlayer settings. Choose **Save** to persist your preferences. To remove a saved token, choose **Replace token**, accept an empty field and save.

With **Scrobbling: On** and **Remember: Yes** saved, HippoPlayer automatically resumes scrobbling on launch. It checks the token in the background and shows **Connected** with your username when available. You don't need to press **Test connection**. Servers without token validation show **Connected** after the first successful submission.

HippoPlayer sends **Now Playing** for tracks longer than 30 seconds with a known duration, artist and title. It submits one listen after you play half the track or four minutes, whichever comes first. Pauses and jumps through a track don't count. Replaying a track starts a new listen. Submissions include the artist, title, album when available, duration, player name and version, and the start time for completed listens.

This works for ordinary audio files such as MP3, AAC/M4A, FLAC, Ogg and Opus. Live radio, tracker modules and chiptunes are excluded. Check the Scrobble tab for submission status. Failed submissions aren't queued for later.

### Troubleshooting projectM

If a preset fails to load, HippoPlayer tries up to two more. If projectM cannot start or render, the built-in visualiser opens for that session. Your engine preference is retained, so pressing **5** again after closing the visualiser retries projectM. If a previous version saved **Built-in** after a failure, select **projectM** in **Visual** first.

For diagnostics, quit HippoPlayer, set `HIPPO_PROJECTM_DEBUG=1` in the environment and start it again. Play a track, press **5** and let it run for a few seconds. The `projectm.log` file includes preset paths, graphics and library details, frame statistics and audio levels. On macOS, diagnostic mode limits readback to 1280×720 at about 30 fps. Unset the variable and restart to return to normal rendering.

Default log directories:

- Linux: `~/.local/share/HippoPlayer/HippoPlayer/`
- macOS: `~/Library/Application Support/HippoPlayer/HippoPlayer/`
- Windows: `%LOCALAPPDATA%\HippoPlayer\HippoPlayer\`

### Online search

**Ctrl+S** opens the source selector for **Modland**, **Radio**, **Archive.org audio** and **HVSC (local)**. The last source is remembered.

- **Radio:** Entering a station name searches Radio Browser. Leaving the query empty loads the curated [72FM `radio-playlists`](https://alondrilich.github.io/radio-playlists/) index and offers **Top 500**, **Genres** and **Countries**. Opening a theme shows its stations with their broadcast names. In theme lists, **W** saves the original curated M3U to a file, and **Enter** opens the station list. Backspace returns to the previous result level. Cached playlists and indexes remain usable offline.
- **Archive.org audio:** Searches audio items with an optional **Live Music Archive only** filter. Opening an item expands its playable audio files into a track list; missing columns and derivative duplicates are collapsed, and tracks stream directly from Archive.org with title, artist and album metadata. In an Archive track list or any list containing Archive download URLs, the context menu can save the selected tracks or all Archive tracks to a local folder. Files are written into an album-named subfolder (or `Archive-downloads` when no album metadata exists) as `Artist - Song Name - Album.ext`; existing files are not overwritten.
- **HVSC (local):** Select an extracted HVSC folder or its `C64Music` directory. Empty-query browsing offers **Composers**, **Games** and **Demos**; text queries search paths plus `DOCUMENTS/STIL.txt` and are limited to 2,000 results. `DOCUMENTS/Songlengths.md5` supplies subtune lengths when playing local HVSC SIDs. This is optional; Modland already mirrors the complete HVSC collection online.
- The playlist context menu also offers **Open files**, **Load playlist** and **Save playlist**, with their shortcuts shown. **W** exports the current playlist with `#EXTINF`, `#EXTART` and `#EXTALB` metadata when available.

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
- Drag-and-drop of files or folders from the desktop behaves like row reordering when dropped over the main playlist: a blue insertion line shows the drop point and the items are inserted there (with edge auto-scrolling). Drops outside the main list or over other views still append to the playlist. External drops always copy; the source is never moved or deleted.
- Network shares can be dragged from Linux file managers, Finder or Explorer. Files play directly from the mounted network share and are not copied into the local cache; FLAC and other Qt Multimedia formats stream and seek through the mount. Folder drops are scanned asynchronously and add the mounted paths. On KDE/Dolphin, `smb://` drops use KIOFuse when available; on GNOME/XFCE and other Linux desktops, GVFS mounts and raw URLs are supported through the existing mount or `gio mount`. Finder and Explorer normally provide mounted paths or UNC paths directly. URL-backed entries are re-resolved after a restart when the mount path changes. If a network location cannot be resolved or its share is unmounted, the player shows an error in its status line instead of accepting the drop silently.

#### List menu

Right-click the list-view icon above the scrollbar, or right-click empty space in the list, to open the list menu. Besides choosing the main list, favourites, file browser or search view, it offers:

- Select all, select none and invert selection.
- Move selected up/down.
- Remove selected, crop to selection, remove duplicate tracks and clear the playlist.
- Reverse order, randomize order, sort by filename (`S`), sort by folder, or sort by album metadata. Folder sorting groups by directory before filename, so artist/album/mood folder structures stay together. Album-metadata sorting reads missing tags in the background and falls back to the containing folder when an album tag is absent.
- Files imported from folders are grouped by their immediate parent directory, with filenames sorted inside each group, so albums remain together immediately after import. Every directory that directly contains music gets a divider named after that folder, including nested album folders; its colour follows the **List** preference. Clearing or replacing the main list cancels any active folder scanning so no further tracks are added from the old scan.
- Playlist rows show concise `Title [Artist]` labels; album information remains available for album sorting, Information view and the folded title bar. Manually added dividers can use **Default**, **Blue**, **Black** or **White** Amiga palette styling, chosen in the Add divider dialog.

Right-clicking a track row still toggles it as a favourite, including while multiple rows are selected.

Only one HippoPlayer instance runs per user session; launching it again brings the existing main window to the front. HippoPlayer remembers which windows were open, each window's position, and whether a window was folded, then restores them on the next launch. Saved positions are ignored when they are no longer on a connected screen. Window visibility and fold state are restored independently of the playlist **Keep list** setting. On Wayland desktops that provide XWayland, HippoPlayer uses the X11 backend automatically so window positions and the depth gadget work. Set `HIPPO_NATIVE_WAYLAND=1` to force native Wayland; there the compositor controls top-level positions and the depth gadget cannot lower windows, so it does nothing rather than minimize. `1`–`4` toggle the visualisers from any HippoPlayer window, including active scopes, preferences and information.

Internet radio streams show the current track title and station name in the player instead of the URL. Open **i** for station, genre, bitrate, codec and stream URL details. Streams without SHOUTcast/ICEcast metadata fall back to the hostname.

**Once** stops at the end of the list. **Loop** wraps, **Song** repeats the current song, **Rand** picks another item. Click the mode button to cycle, or right-click to cycle backwards. The first Modland search downloads an index (about 6 MB), cached for a week. Matching paths must contain all entered words; results are limited to 2,000. Played modules are cached under the Qt user cache directory.

## Desktop integration

Linux gets a `.desktop` launcher, icon and MPRIS media controls. macOS and Windows have their own window management; MPRIS is Linux-only, and system media-control integration is not yet available there.

## Building from source

See [BUILDING.md](BUILDING.md) for build requirements, local installation, platform packaging (Linux AppImage, macOS DMG, Windows ZIP) and the release workflow.

HippoPlayer is licensed under GPL-2.0-or-later; see [COPYING](COPYING) and [NOTICE.md](NOTICE.md).

## Compatibility

- Qt Multimedia: MP3, Ogg Vorbis, AAC/M4A, FLAC, Opus, WAV and other codecs provided by the system backend.
- libopenmpt: MOD, XM, S3M, IT, MED, OctaMED (`.med`, `.mmd0`–`.mmd3`), Oktalyzer (`.okt`, `.okta`, or any file beginning with `OKTASONG` regardless of extension), X-Tracker DMF and other supported tracker formats, including Amiga-style `mod.name` filenames. PatternScope and per-channel meters use the module's playback state.
- DefleMask DMF: detected by file signature (raw or zlib-compressed) and played in real time by the embedded Furnace engine. Truncated zlib checksums and a missing byte inside sample data are repaired when the music data can be recovered. Seeking and waveform/spectrum scopes work; PatternScope is not available. Playback may differ slightly from DefleMask.
- FamiTracker FTM: FamiTracker and Dn-FamiTracker modules (raw or zlib-compressed signatures) stream in real time through the embedded Furnace engine. Files without a FamiTracker signature are rejected. Waveform/spectrum scopes and seeking work; PatternScope is not available.
- Furnace modules: native `.fur` modules (raw or zlib-compressed) stream through the same embedded Furnace engine, including title, system, author, duration, seeking and waveform/spectrum scopes. PatternScope is not available.
- Game Music Emu: supported console formats including NSF, SPC, GBS and VGM. SID and RealSID files (`.sid`, `.rsid`) plus C64 Sidplayer and Stereo Sidplayer `.mus` modules use optional libsidplayfp; a Stereo Sidplayer `.mus` automatically loads its companion `.str` file when present. On slower hardware HippoPlayer automatically switches from reSIDfp to the lower-CPU reSID fast emulation when needed. SID tunes have no automatic length detection or seeking; use Next or Eject. Folder scans identify Sidplayer `.mus` files by content. The Modland SID filter includes Sidplayer and complete Stereo Sidplayer pairs. HippoPlayer fetches both files automatically. When saving a stereo tune, choose a `.mus` name whose companion `.str` does not already exist. The `.mus` extension is shared by unrelated formats. Optional local builds also recognise Doom/DMX scores (libADLMIDI) and FAC SoundTracker 2 BLOAD images (libkss plus FST2.BIN). Find FAC SoundTracker under **Modland → Chiptunes**. External FAC sample kits, MVS Tracker, Nick Jones Ad Lib MUS and Karl Morton MUS are not supported.
- Experimental local builds with **libkss** add MSX MGSDRV (`.mgs`), MoonBlaster (`.mbm`, playback format without external banks), MuSICA (`.bgm`) and FM-enabled MSX KSS. Search under **Chiptunes** on Modland. These tracks stop at the driver end signal or fade after two detected loops or five minutes. Simple non-looping AY-3-8910-only VGM/VGZ logs also use the MSX chip emulator. These experimental renderers do not support seeking.
- This release uses native folder/save dialogs, a native macOS Open panel, and a cross-platform Open dialog on Linux/Windows so files and folders can be selected together. It includes a subset of the original preferences and does not include the Amiga-only replay plugins, ARexx, MIDI synthesis, every online provider, or original binary program files. Exotic formats such as TFMX and AHX are not covered by the current replay engines.

## Credits

Modern audio formats — MP3, AAC/M4A, FLAC, Ogg Vorbis, Opus, WAV and the other codecs supported by the system backend — are decoded by [Qt Multimedia](https://doc.qt.io/qt-6/qtmultimedia-index.html) using its [FFmpeg](https://ffmpeg.org/) multimedia backend. Qt 6 is © The Qt Company and contributors and is distributed under the LGPLv3/GPLv3 with Qt's GPL exception and other licenses; FFmpeg is © the FFmpeg developers and is distributed under its LGPL/GPL license. Tracker module playback uses [libopenmpt](https://lib.openmpt.org/), © OpenMPT contributors, under the BSD 3-Clause license. Console chiptune playback uses [Game Music Emu](https://github.com/libgme/game-music-emu), © Game Music Emu contributors, under LGPL-2.1-or-later. SID playback uses [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) with reSIDfp (or reSID fast fallback on slower hardware), © libsidplayfp contributors, under GPL-2.0-or-later. The player's MP3, Ogg, AAC, FLAC and Opus support therefore comes from Qt Multimedia and FFmpeg; those projects are not part of HippoPlayer itself and keep their own copyrights and licenses. Modland archive indexing uses [libarchive](https://www.libarchive.org/) (BSD-2-Clause) and [zlib](https://zlib.net/) (zlib License). Radio station search uses the public-domain [Radio Browser](https://www.radio-browser.info) directory, and curated radio playlists come from [72FM `radio-playlists`](https://github.com/AlonDrilich/radio-playlists) (playlists CC0 1.0). Archive.org search and streaming use the public Archive.org metadata/search APIs; recordings remain subject to their own terms. The [High Voltage SID Collection](https://hvsc.c64.org/) remains a separate freeware collection and is read only from a local copy selected by the user.

Transport bitmaps and layout adapted from [HippoPlayer 2.45](https://github.com/koobo/HippoPlayer/tree/v2.45). The button frames, view and resize icons and folded corners use [2.59's `puu016.s`](https://github.com/koobo/HippoPlayer/blob/v2.59/puu016.s). The idle artwork and launcher icon were decoded from `gfx/hip.raw` and `dist/HiP.info` in [HippoPlayer 2.67](https://github.com/koobo/HippoPlayer/tree/v2.67), using the Workbench palette. See [the original MIT notice](assets/LICENSE.md).

DefleMask `.dmf` and FamiTracker `.ftm` playback uses the [Furnace](https://github.com/tildearrow/furnace) headless engine by tildearrow and contributors, embedded via `third_party/furnace`. Furnace is licensed under GPL-2.0-or-later; see its license files in `share/licenses/hippo` or `third_party/furnace`. HippoPlayer's combined work is distributed under GPL-2.0-or-later; the original HippoPlayer assets/file left under `assets/` retain their MIT notice, and Topaz keeps its GPL plus font exception.

HippoPlayer's `topaz_text_attr` specifies `topaz.font` at size 8. This port uses the [TrueSchool A1200 bitmap release of Topaz](https://github.com/rewtnull/amigafonts), with one logical row per doubled scanline pair. Topaz © AmigaInc.; raw version © dMG/t!s^dS! See the [font credits](assets/Topaz-README.txt), [GPL](assets/GPL-2.0.txt) and [font exception](assets/Font-exception-2.0.txt).
