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
