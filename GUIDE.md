# HippoPlayer user guide

## Play music

- **Add** appends files or folders without starting playback. You can also drop them onto the player. Drop over the playlist to insert at the blue line.
- **New** replaces the playlist and starts playback. **P** loads a playlist and **W** saves it.
- In the picker, select files, folders, or both and click **Open**. Double-click a folder to browse into it. The picker remembers where you were browsing.
- Double-click a track or press **Enter** to play it. **Space** pauses or resumes; **Esc** ejects. **K/L** go to the previous or next track. Use **+/−** or the volume slider to adjust volume.
- Use the seek bar or **`,` / `.`** to jump back or forward. **Left/Right** change subsongs; for single-song files they seek instead. **Shift+Left/Right** always seek.
- The playback-mode button cycles through **Once** (stop at the end), **Loop** (wrap around), **Song** (repeat the current song) and **Rand** (pick another track).

Click **?** beside playback mode for the full shortcut list. Hover over buttons for tooltips. A folded button corner indicates a right-click action.

## Work with playlists

- **Shift+M** cycles through the playlist, favourites, file browser and search results. In the file browser, **Enter** opens a folder and the **...** row (or **Backspace**) goes up. Select a folder and click **Add** to import it.
- Click a row to select it, **Ctrl/Cmd+click** to toggle it, or **Shift+click** to select a range. Right-click a track to toggle its favourite status.
- Drag selected rows or use **Alt+Up/Down** to reorder them. To move a block with **M**, mark it, select a destination and press **M** again.
- **Delete** removes selected rows. Right-click the list-view icon or empty list space for sorting, deduplication, selection and other playlist actions. Right-click **M** to add a heading.
- **Folder imports use disc and track order by default.** Tracks inside each folder are ordered by album, disc number and track number from their tags once metadata is read, falling back to natural filename order when tags are missing. Multi-disc albums in a flat folder therefore open in disc/track order with `Disc N` headings instead of being interleaved by filename.
- The **Sort by** menu orders the whole playlist and can sort either direction: folder default (album, disc, track inside each folder), filename (natural numeric order; **S** sorts A to Z), folder name, folder newest/oldest (by the newest file inside each folder), album (disc and track order), album year, artist, or file modification time. Sorting ignores automatic folder dividers, so tracks can move between folders; folder dividers are rebuilt from the sorted result. Manually added headings remain section boundaries, and **Reverse order** / **Randomize order** reorder tracks within those sections without shuffling dividers.
- Automatic dividers mark useful groups without blocking sorting:
  - **Folder dividers** follow the folder depth setting and stay visible after every sort. **Preferences → List** sets their colour and depth (**Off**, **1**, **2**, **3**); depth 2 gives headings such as `Artist / Album`. **Apply to N dividers** converts matching older headings in one step and offers **Undo**.
  - **Album and disc dividers** appear with the default folder order and after **Sort by → Album** (or album year), using the same colour as folder dividers. **Preferences → List → Album divider names** chooses their source:
    - **Folder names** (default) uses the folder heading as the album name, so small differences between a folder name and the embedded album tag do not create a second heading. Folders containing several distinct albums still show metadata album headings to divide them, and loose files or folder depth **Off** fall back to metadata album headings.
    - **Album tags** uses embedded album tags as the album headings and hides the matching folder heading, which is useful when albums are not arranged correctly on disk. Tracks without an album tag keep folder headings.
    Multi-disc albums with disc tags get `Disc N` headings in either mode, so a flat box-set folder is separated into its discs in track order. Sorting by another key hides album/disc dividers because that order no longer preserves the album structure; they reappear the next time you sort by album or use the default order. Release-year headings appear with album-year sorting, modified-year headings with file-modified sorting, and artist headings with artist sorting.
- **Preferences → List → Format** changes track labels with a live preview. Available fields include `{title}`, `{artist}`, `{album}`, `{track}`, `{disc}`, `{year}`, `{filename}`, `{ext}` and `{folder}`.
- HippoPlayer reads file tags across the whole playlist in the background, starting with the tracks you can see. Several tags are read at once, and finished tag information is saved so it does not need to be read again after a relaunch. Right-click the list-view button and choose **Refresh playlist metadata** to reread the file tags for the main playlist.
- Folder imports are saved as they progress. The status line shows **Scanning** while folders are being read. Once that finishes, **Fetching data** appears while background tags are still being fetched. If you quit partway through, the remaining folders continue on the next launch without duplicating tracks. If a folder is unavailable, the import pauses; use **Retry paused imports** or **Cancel remaining imports** from the list menu.

## Find and save tracks

Press **Ctrl+S** and choose a source:

| Source | What to do |
|---|---|
| Modland | Search the catalogue, then play a result or save the highlighted module with **Ctrl+G**. |
| Radio | Enter a station name, or leave it blank to browse station lists. **Ctrl+U** opens a known HTTP(S) stream URL. |
| Archive.org | Open a result to see its tracks. Select tracks and press **Ctrl+G** to save them, or use the list menu to save all Archive.org tracks in that list. |
| Local HVSC | Choose your extracted HVSC folder, then browse its regular `MUSICIANS` / `GAMES` / `DEMOS` folder tree or search the collection. Adding or dropping an HVSC folder (`HVSC` or `C64Music`) through **Add** / **New** opens this folder tree directly and remembers the folder for later HVSC searches. |
| Online media | Leave the search box empty to choose **Songs**, **Albums** or **Playlists**. Entering a query searches songs directly. Album results show the artist, track count and total length; select an album and press **I** to see its track list without opening it. Open an album or playlist to see its tracks. Press **Ctrl+G** to save selected online tracks, or use the list menu to save selected/all online tracks in that list. Saved tracks are grouped in an album-named folder (or a fallback folder when no album is available) and named `Artist - Title.ext` from metadata. Failed tracks are retried once automatically; tracks that still fail are listed with their errors. |

Use **Enter** (or double-click) to open a result group or play a track, the **...** row at the top of Radio, Archive.org, online media and HVSC sub-results to go back, **Backspace** to go back, and **Add** to copy tracks to the playlist. While a search or loading step is running, the selected item pulses slowly (or a pulsing **Searching…** row appears when the list is empty) until the results arrive.

### Online media playback and saving

HippoPlayer uses the official nightly `yt-dlp` binary and a small QuickJS runtime, which are not bundled with the package. The first online-media action that needs them shows a confirmation dialog describing the download (about 45 MB): **OK** downloads and verifies them into the app data folder and keeps them updated automatically; **Cancel** leaves them uninstalled and cancels that action. Downloaded binaries are stored with owner-only permissions; on macOS the quarantine attribute is cleared after checksum verification so Gatekeeper does not block them separately from HippoPlayer. If Deno or Node is installed, it is used instead of the managed QuickJS runtime. Audio is cached locally before playback, so replaying a track is immediate. While an online track is playing from an album or list in Once or Loop mode, HippoPlayer quietly prefetches the next track into the cache so the following song starts without waiting. **Ctrl+U** also accepts an online video, playlist or album URL.

Saved online tracks keep the original best audio stream (usually M4A/AAC) instead of re-encoding to a lossy format; when FFmpeg is available, title/artist/album tags are embedded into the saved file.

The main display and **I** information window show the track title, channel or artist, album (when available), upload date, duration and source URL, followed by the audio format details. Metadata is read from the saved file or a small `.meta.json` file beside the cached audio, falling back to the search result information.

If fetching a track fails temporarily (for example a bot check, HTTP 403 or a network error), HippoPlayer retries the same track with increasing delays and shows the retry status instead of skipping through the rest of the album. Tracks that are genuinely unavailable or DRM-protected are still skipped automatically.

The online-media tab in **Preferences** shows the yt-dlp and JavaScript runtime status, with **Install/Update yt-dlp**, **Delete yt-dlp**, **Auto-update** and **Extra options**. **Delete yt-dlp** removes the downloaded yt-dlp and QuickJS runtime from the application data folder (cached audio is kept); the next online-media action will show the download confirmation again. **Cookies** can optionally load cookies from an installed browser (`Off`, `Auto` or a specific browser) to help when the service asks to sign in or show a bot check. Browser cookies may risk account restrictions, so this is off by default.

On ordinary home connections search, playback and saving work without manual setup. If the service has flagged your IP address (for example on a VPN, datacenter or shared network), no local setting is guaranteed to bypass that; enabling cookies is the available fallback.

## Player windows and visualisers

- **Pr** opens Preferences. **General** sets scale, Windowshade and whether the playlist is restored on launch. Drag a title bar to move a window. With Windowshade on, double-click the title bar to fold or unfold it.
- **Safe start:** if saved settings or an unfinished import cause trouble, hold **Shift** while launching HippoPlayer (for example, while clicking its launcher icon), or run `hippo --safe-start` in a terminal. This opens a temporary empty session with fresh settings. Closing it leaves your saved playlist, settings and any unfinished imports untouched. Use the terminal option if your desktop does not pass the held Shift key to the app.
- **I** opens track information. **1–4** toggle the waveform, spectrum, pattern and channel-meter windows.
- **5** opens the full-screen visualiser. Use **5/Esc** to exit. **Tab** switches between Built-in and projectM for the session; **Preferences → Visualizer** sets the startup engine, effect or preset, cycling interval, and overlay mode.

| In full-screen mode | Action |
|---|---|
| **Left/Right** | Previous or next effect or preset |
| **K/L**, **Space** | Previous or next track; pause or resume |
| **X** | Lock the current effect or preset, or resume automatic cycling |
| **T/A**, **I** | Toggle the track overlay; show the effect or preset name |
| **C**, **Shift+C** | Cycle built-in palettes; regenerate the **Random** palette while selected |
| **R** | Pick a random projectM preset |

## Preferences

- **SID** adjusts chip model, clock, and emulation settings. Changes apply when the next SID tune loads.
- **Modland** selects which formats appear in search results.
- The online-media **Preferences** tab manages the self-updating yt-dlp and QuickJS binaries (including **Delete yt-dlp**), auto-update, optional browser cookies and extra yt-dlp arguments.
- **Scrobble** connects to ListenBrainz or a compatible server. Set the server and token, test the connection, then enable scrobbling. **Remember** stores the token unencrypted in local settings; leave it off for session-only use.
- **Updates** controls optional automatic update checks (on by default). **Check now** searches GitHub Releases; when a newer version exists, a non-blocking notice appears and can be dismissed. Windows installs can download, verify and install updates after confirmation (per-user installs update without elevation; all-users installs ask for UAC). Portable Windows copies only download the new ZIP. macOS offers the PKG installer and a copy-ready `xattr` command for DMG installs. Linux manual AppImage installs open the release page.
- **Save** stores your preferences. **Ctrl+Q** saves and quits from the main player.
- Save and download dialogs remember the last folder you chose.
