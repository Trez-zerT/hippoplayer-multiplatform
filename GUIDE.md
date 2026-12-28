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

- **Shift+M** cycles through the playlist, favourites, file browser and search results. In the file browser, **Enter** opens a folder and **Backspace** goes up. Select a folder and click **Add** to import it.
- Click a row to select it, **Ctrl/Cmd+click** to toggle it, or **Shift+click** to select a range. Right-click a track to toggle its favourite status.
- Drag selected rows or use **Alt+Up/Down** to reorder them. To move a block with **M**, mark it, select a destination and press **M** again.
- **Delete** removes selected rows. Right-click the list-view icon or empty list space for sorting, deduplication, selection and other playlist actions. Right-click **M** to add a heading.
- **Preferences → List** sets automatic divider colours and depth (**Off**, **1**, **2**, **3**). Depth 2 gives headings such as `Artist / Album`. **Apply to N dividers** converts matching older headings in one step and offers **Undo**. **Format** changes track labels with a live preview.
- HippoPlayer reads file tags across the whole playlist in the background, starting with the tracks you can see. Several tags are read at once, and finished tag information is saved so it does not need to be read again after a relaunch. Right-click the list-view button and choose **Refresh playlist metadata** to reread the file tags for the main playlist.
- Folder imports are saved as they progress. The status line shows **Scanning** while folders are being read. Once that finishes, **Fetching data** appears while background tags are still being fetched. If you quit partway through, the remaining folders continue on the next launch without duplicating tracks. If a folder is unavailable, the import pauses; use **Retry paused imports** or **Cancel remaining imports** from the list menu.

## Find and save tracks

Press **Ctrl+S** and choose a source:

| Source | What to do |
|---|---|
| Modland | Search the catalogue, then play a result or save the highlighted module with **Ctrl+G**. |
| Radio | Enter a station name, or leave it blank to browse station lists. **Ctrl+U** opens a known HTTP(S) stream URL. |
| Archive.org | Open a result to see its tracks. Select tracks and press **Ctrl+G** to save them, or use the list menu to save all Archive.org tracks in that list. |
| Local HVSC | Choose your extracted HVSC folder, then browse or search the collection. |

Use **Enter** to open a result group or play a track, **Backspace** to go back, and **Add** to copy tracks to the playlist.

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
- **Scrobble** connects to ListenBrainz or a compatible server. Set the server and token, test the connection, then enable scrobbling. **Remember** stores the token unencrypted in local settings; leave it off for session-only use.
- **Save** stores your preferences. **Ctrl+Q** saves and quits from the main player.
