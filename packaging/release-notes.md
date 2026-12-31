## What's new in 1.1.9

- **Improved playlist sorting** using the track, disc, album, artist and year tags embedded in music files. Folder imports now default to album, disc and track order, so tracks from different albums in one folder no longer mix together by filename. The **Sort by** menu adds album year, artist, folder date and file date choices, both directions; folder dividers no longer block sorting, and rows show the chosen order immediately.
- **Multi-disc releases** are separated into **Disc 1**, **Disc 2**, … headings and keep each disc's tracks in the correct order, including flat box-set folders such as *The Overmuch Box*. Album and disc dividers use the folder divider colour, omit a redundant album heading that matches the folder name, and disappear when another sort breaks the album grouping before returning when you sort by album again.

## What's new in 1.1.8

- **Additional online sources:** **Ctrl+S** now searches additional online audio and video catalogues alongside Modland, Radio, Archive.org and local HVSC. Songs, albums and playlists can be browsed; album rows show the artist, track count and length, and **I** previews a track list without opening it.
- **Online playback and saving:** tracks from additional online sources are cached locally for instant replay, and the next track is quietly prefetched in Once and Loop modes. Playback retries temporary network failures instead of skipping through the list. Saved tracks use album folders and `Artist - Title` names, keep the original audio stream (usually M4A/AAC) with embedded tags when FFmpeg is available, retry failed tracks, and list any that still fail.
- **Online source settings:** the final **Preferences** tab manages the helper tools, with first-use download confirmation, automatic updates, optional browser cookies, extra options and a **Delete** option. Save and download dialogs remember the last folder you chose.
- **Search feedback and navigation:** while a search or loading step is running, the selected item pulses slowly, or a pulsing **Searching…** row appears in an empty list. Hierarchical results and the file browser now include a **...** parent row for mouse navigation; **Backspace** still works.

## What's new in 1.1.7

- **Faster background scans of metadata:** HippoPlayer reads tags for the whole playlist in the background, starting with the tracks you can see. Finished tag information is kept when you quit, so it doesn't need to be read again next time. The status line shows **Scanning** while folders are read and **Fetching data** while tags are fetched. Use **Refresh playlist metadata** to reread tags.
- **Resumable folder imports:** If you quit during a large import, the remaining folders continue on the next launch without duplicating tracks. If a folder is unavailable, the import pauses instead of being skipped; use **Retry paused imports** or **Cancel remaining imports** from the list menu.
- **Improved icon fidelity:** App and launcher icons have been updated to match the original artwork more closely.
- **Safe start:** Hold **Shift** while launching HippoPlayer, or run `hippo --safe-start` from a terminal, to open a temporary empty session. Your saved playlist, settings and any unfinished imports are left untouched when you close it. The terminal option is useful on desktops that do not pass the held Shift key to the app.

## What's new in 1.1.6

- **M4A playback:** Updated the bundled Qt Multimedia backend to fix local M4A files that appeared to be playing but stayed silent at 0:00. Affected files contain embedded cover art and certain edit lists.

## What's new in 1.1.5

- **Window focus:** The title bar and its buttons change colour as soon as the window gains or loses focus, even when playback is paused. Playback still redraws only the regions that change.
- **macOS:** Adjusted the shutdown sequence to reduce the risk of a crash when quitting.

## What's new in 1.1.4

- **Lower CPU use with the player visible.** Playback updates redraw only the changed pixels around the counter, status and seek thumb. Fractional display scaling no longer causes those updates to rescale the whole window. Closed scopes skip audio analysis and copying they don't need.
- **Full-screen visualizers.** **Tab** switches engines for the session, **K/L** change tracks, **Left/Right** change effects or presets, and **X** locks or resumes cycling. Built-in scenes vary more between launches. Vertical Bars always rise from the bottom and slowly expand, contract and drift. **C** cycles palettes and **Shift+C** regenerates the selected **Random** palette.
- **Playlist and picker.** Folder dividers support **Off** and **1–3** folder levels, defaulting to **2**. Colour buttons preview the actual colours, and matching legacy dividers can be converted in one step and undone. The file picker remembers the folder you were browsing. **New** starts playback; **Add** and drag-and-drop only add tracks.
- **Shortcuts.** The **?** button beside playback mode opens a compact, grouped reference. **Ctrl+G** saves selected Archive.org tracks as well as Modland modules. Search is **Ctrl+S** and volume uses **+/−**.
- **Builds.** The release workflow reuses cached dependencies and presets; Linux and macOS also reuse compiler output.

## What's new in 1.1.3

- **Reworked built-in visualizers:** Copper Bars now orbit two invisible horizontal cylinders with variable thickness, depth sorting and overlapping bars; two slimmer bars circle the inner cylinder in the opposite direction and speed up with the beat. The Plasma, Checker Floor and Rotozoomer effects were refined, the midrange analyser bug was fixed, and starting positions respond to the first music. Rendering and scaling are faster and use less CPU.
- A festive environment
- **Track overlay and controls:** press **T** or **A** in any visualizer to show the playing track for five seconds even when Overlay is Off; press again to hide it. Press **I** for effect/preset names, **C** to cycle built-in palettes and **L** to lock the current effect or preset. Full-screen visualizers are confirmed working on Linux x86_64, Windows, and macOS Apple Silicon and Intel.
- **Playlist row formatting:** **Preferences → List → Format** edits the row template with clickable `{title}`, `{artist}`, `{album}`, `{filename}`, `{ext}` and `{folder}` tokens, presets, a live preview and Restore Defaults. Empty fields lose redundant brackets and separators, and the format is saved between runs.
- **Sidplayer and Modland:** Sidplayer `.mus` folder imports and Modland search are fixed. The SID filter now includes complete Stereo Sidplayer pairs and downloads the companion `.str` automatically; saving a stereo tune writes both files.
- **Reliability and performance:** fixed final audio blocks being dropped while draining, stopped unnecessary PCM snapshot activity when idle or paused, cancelled delayed radio-playlist responses after Stop, fixed album-sort cancellation when switching views, and moved metadata reads and folder checks off the GUI thread. The executable is smaller and built-in visualizer scaling is substantially faster.
- Optional experimental MSX, FAC SoundTracker 2 and Doom/DMX playback decoders remain local build options and are not included in these packages.

## What's new in 1.2.0

- **Scrobbling:** added optional ListenBrainz and ListenBrainz-compatible scrobbling to **Preferences → Scrobble**. Enter a personal token for `https://api.listenbrainz.org` or your own compatible API base URL, test the connection, and enable scrobbling. HippoPlayer checks the token automatically at startup and sends **Now Playing** plus a listen after 50% of a track or four minutes of playback. Pauses and seeks don't count as playback, repeated tracks are submitted once, and tracks must be longer than 30 seconds with artist and title metadata. Radio streams, tracker modules and chiptunes are excluded. Failed submissions aren't queued. Tokens are session-only unless **Remember: Yes** is enabled, in which case they are stored unencrypted in local settings.
- **Preferences layout:** the tabs are now arranged in two rows: **General**, **SID**, **Modland** on the first row and **List**, **Visualizer**, **Scrobble** on the second, restoring the full **Visualizer** label.
- **Built-in visualizers:** the plasma effect now drifts slowly like a lava lamp with a gentler music-driven colour and brightness pulse. The starfield gained a striped horizon sun, bass-driven warp surges and star glints, and pulsing horizon and floor-grid lights; the floor's travel speed is unchanged. Built-in audio reactions use smoothed envelopes to stay controlled.
- **projectM fixes:** preset loading now parses decimal numbers consistently regardless of the system locale, fixing blank or corrupted presets under comma-decimal locales. macOS blur-texture presets now preserve the active framebuffer, fixing failures on the offscreen renderer. Full-screen projectM animation was verified on Apple Silicon (M1 Pro); Linux remains verified, and the Windows projectM fix from 1.1.2 still awaits native GPU verification.
- **Linux ARM64 (Raspberry Pi 4/5):** added a self-contained `linux-aarch64` AppImage for 64-bit ARM systems. It requires glibc 2.38 or newer, such as 64-bit Raspberry Pi OS Trixie or newer, Debian 13+, or Ubuntu 24.04+. All release packages include projectM and its bundled presets.

## What's new in 1.1.2

- **Experimental Windows/macOS bugfix release.**
- **Windows:** initialize GLEW in the projectM OpenGL context before creating projectM. This fixes the crash in the projectM visualiser; the built-in visualiser remains available.
- **macOS:** render projectM into an offscreen OpenGL context and framebuffer, read the frame back into an image, and present it through the normal raster widget path used by the built-in visualiser. This avoids the broken macOS window-surface OpenGL path.
- Linux behaviour is unchanged. These Windows and macOS projectM fixes are experimental and should be verified on the target systems.

## What's new in 1.1.1

- **projectM 4 is now bundled and ready to run in every build**, including its classic MilkDrop preset collection and texture pack. It is the default full-screen visualiser (key **5**); the built-in Amiga-style visualiser remains available as the fallback and as a selectable engine in **Preferences → Visual**.
- If projectM cannot start (for example, unavailable OpenGL support or missing presets), HippoPlayer automatically switches to the built-in visualiser and remembers that choice.
- Added the projectM runtime and preset packs to the Linux AppImage, macOS DMGs and Windows portable ZIP packaging, plus the upstream license notices.
- Visualiser status: on **Linux**, both the built-in visualiser and projectM are known to work. On **macOS**, only the built-in visualiser is known to work; projectM rendering on macOS is still unresolved, so select **Built-in** under **Preferences → Visual** if needed. On **Windows**, the visualisers have not yet been tested.

## What's new in 1.1.0

- Added a full-screen visualiser (key **5**) with six built-in Amiga-style effects: **Copper bars**, **Vertical bars**, **Plasma**, **Checker floor**, **Rotozoomer** and **Starfield**. Rendering uses a low-resolution indexed framebuffer whose height follows the display aspect ratio, 12-bit RGB palettes, stepped ramps and nearest-neighbour scaling, without dithering.
- Added five curated built-in palette themes (**Copper**, **Ice**, **Sunset**, **Emerald** and **Violet Dusk**) selected per launch, with **C** to cycle themes for the current session, occasional gentle hue cycling and slight per-launch variation in bar thickness, animation speed and hue-cycle intensity. Copper bars are slightly quicker and stay within separate lanes.
- Built-in bars now follow the same logarithmic FFT frequency bands as the Spectrum scope. The shared analyser uses a wider 2048-frame window with sub-bin interpolation, so bass bands move independently. Plasma, copper bars, checker stars and the starfield respond to live audio.
- Added **projectM 4** MilkDrop visualisation support, with preset selection/random cycling, automatic change interval, native full-resolution rendering, preset lock and name notice.
- Added a **Visual** preferences tab for the default visualiser engine, built-in effect, projectM preset, change interval and now-playing overlay mode, with hints for the visualiser keys. Press **I** to show the current effect/theme or projectM preset name; press **L** to lock the current automatic effect or preset. The mouse cursor is hidden while the visualiser is open.
- The visualiser shows **Artist - Track - Album** (available fields only) when the track changes, including late metadata and radio updates.
- Reorganised the Windows portable package around a native root `HippoPlayer.exe` launcher, with application binaries in `app/`, Qt plugins in `plugins/`, assets in `resources/` and licenses in `licenses/`.

## What's new in 1.0.6

- Added unified online search for **Modland**, **Radio**, **Archive.org audio** and a local **High Voltage SID Collection**. Radio search uses Radio Browser and includes curated Top 500, genre and country playlists from 72FM `radio-playlists`, with direct M3U saving. Archive.org search expands items into metadata-rich track lists, and local HVSC browsing supports STIL search and Songlengths durations.
- Added rich playlist metadata support: `#EXTINF`, `#EXTART`, `#EXTALB` and quoted attributes in M3U/M3U8, paired metadata in PLS, Archive.org item metadata and embedded tags from remote audio. Rows use concise **Title [Artist]** labels while retaining album metadata for sorting and information.
- Added local saving of Archive.org tracks with metadata-based album folders and `Artist - Song - Album.ext` filenames, atomic downloads and collision-safe naming.
- Reworked folder imports and list organization: directories are grouped by immediate parent with folder-name dividers, folder and metadata-album sorting are available, and divider colours use the Amiga palette with a List preference for scanned folders. Manual dividers can choose Default, Blue, Black or White styling.
- Made large folder and network imports progressive and non-blocking, preserving the user's cursor, selection and scroll position. Clearing or replacing the list cancels active scans, and startup no longer waits on stale network mount paths.
- Added direct streaming from SMB/KIOFuse, GVFS, `gio mount`, UNC paths and macOS mounted network volumes, with asynchronous remounting of saved remote entries and no automatic local copying. Dragged M3U playlists now open correctly.
- Added Windowshade folding with a preference to disable it, restored open/folded windows at startup, and a static metadata line with compact playback counter in the folded main title bar.
- Added single-instance behaviour: launching HippoPlayer again raises the existing window instead of starting a second copy.
- Improved Shortcut discoverability with Open/Load/Save entries in the list menu, Prg tooltips, an expanded Information cheat sheet and radio theme hints.
- Reworked the Spectrum visualiser with calibrated dB bands from 20 Hz to 20,000 Hz and brown-noise weighting so brown noise displays flat.

## What's new in 1.0.5

- Improved audio reliability on slower or busy machines: larger output buffering and prefill, smoother flushing on seek, reduced GUI/audio lock contention for tracker modules, and an automatic lower-CPU SID fallback when reSIDfp cannot keep up.
- Added preferences tabs with shared Save/Close controls. The new up-to-date SID page exposes chip model, C64 model/clock, SID engine, 8580 boost and SID filter overrides, plus header/effective status lines. The new Modland page adds format filters for trackers, SID, chiptunes and DMF/FTM/FUR modules, along with Search Modland and Save selection.
- Song-list rows now show embedded metadata as **Title (Artist - Album)** when available, loaded lazily in the background for visible rows. SID author/released and chiptune author/game are mapped to artist/album.
- External files dropped over the main playlist are inserted at the cursor position with an insertion line and edge auto-scrolling. Holding the right mouse button on a playlist row also opens the list menu.
- The macOS Open dialog now uses the native macOS panel so `/Volumes`, external disks and mounted cloud storage are available while still allowing files and folders to be selected together.
- Reorganized documentation into README, the full user guide and a separate building/releasing guide.

## What's new in 1.0.4

- Fixed module titles loaded from Modland showing a long hexadecimal cache filename when the module has no embedded title (for example **super mario world overworld v2.ftm**). The player now displays the original Modland track name, and MPRIS reports the same name.
- Local modules without embedded titles still fall back to their normal filename.

## What's new in 1.0.3

- Added Winamp-style playlist management: multi-selection with Ctrl/Cmd+click, Shift+click, Shift+arrows, Ctrl+A, Ctrl+I, Ctrl+Shift+A and Ctrl+Space.
- Added synchronized **Alt+Up / Alt+Down** nudging for all selected rows, drag-and-drop block reordering with an insertion line and edge auto-scroll, and multi-row **M** mark-and-move.
- Added multi-row delete, Ctrl+Del crop, Ctrl+Shift+Del clear, and an extended list menu with selection commands, remove duplicates, reverse, randomize and sort.
- Oktalyzer files are now recognized by their `OKTASONG` header regardless of filename extension, including files with no extension.
- Added the full playlist-management documentation to the user guide.

## What's new in 1.0.2

- Added Oktalyzer (`.okta`, `.okt`), OctaMED (`.mmd0`–`.mmd3`), RealSID (`.rsid`) and native Furnace (`.fur`) playback.
- Added C64 Sidplayer and Stereo Sidplayer `.mus` playback through libsidplayfp; a nearby companion `.str` is loaded automatically for stereo tunes.
- The Open dialogs accept highlighted files, folders, or a mix of both, and remember the most recently viewed folder even when the dialog is cancelled.
- Fixed the built-in file browser freezing when **Add** was pressed on `[..]` or a large folder: parent entries are navigation-only and real folders are scanned in the background.
- Fixed the transparent patch in the hippo icon's chin so it displays correctly on dark backgrounds.

## What's new in 1.0.1

- Tracker and chiptune synthesis now runs on a dedicated high-priority audio thread, so resizing or repainting the UI no longer causes playback stutter.
- The main title-bar zoom gadget now zooms/restores the window instead of minimizing the borderless macOS window, and double-clicking the title bar also zooms.
- The depth gadget now sends a window behind other applications on macOS; clicking the window or its Dock icon brings it forward again.
- The New, Add, Insert and Load program dialogs now let you highlight files, folders or both and press **Open**; selected folders are imported recursively. Double-click a folder to browse into it.

## What's new in 1.0

- Initial release for Linux x86_64, macOS (Apple Silicon and Intel) and Windows x86_64.
- Plays tracker modules and modern audio formats, searches Modland, saves playlists and favourites, and includes visualisers, radio stream metadata and Linux MPRIS controls.
