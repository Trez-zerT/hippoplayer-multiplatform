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

## Downloads

- **Linux x86_64:** `HippoPlayer-*-linux-x86_64.AppImage`. Make it executable and run it directly. AppImages normally use FUSE 2; on distributions that do not ship it (for example Ubuntu 24.04 without `libfuse2t64`), run `./HippoPlayer-*-linux-x86_64.AppImage --appimage-extract-and-run` instead. If your desktop does not mark it executable after downloading, run `chmod +x HippoPlayer-*.AppImage` first.
- **macOS (Apple Silicon):** `HippoPlayer-*-macOS-arm64.dmg` (requires macOS 14 or newer).
- **macOS (Intel):** `HippoPlayer-*-macOS-x86_64.dmg` (requires macOS 14 or newer).
- **Windows x86_64:** `HippoPlayer-*-windows-x64.zip`. Extract the whole folder and run `HippoPlayer.exe`; keep the DLLs and plugin folders next to the executable.

## macOS: first launch of this unsigned build

The macOS builds are ad-hoc signed but not notarized with an Apple Developer ID, so Gatekeeper will block the first launch with a message such as “Apple could not verify HippoPlayer is free of malware” or “HippoPlayer is damaged”.

1. Open the downloaded DMG and drag **HippoPlayer** to **Applications**.
2. Try to open HippoPlayer once, then close the warning.
3. Open **System Settings → Privacy & Security**, scroll down to **Security**, and click **Open Anyway** next to HippoPlayer. Confirm with your password or Touch ID, then open HippoPlayer again.
4. If macOS still refuses to launch it, remove the download quarantine flag in Terminal and open the app again:

   ```sh
   xattr -dr com.apple.quarantine /Applications/HippoPlayer.app
   open /Applications/HippoPlayer.app
   ```

Right-click → Open is not a reliable bypass on current macOS versions. Only run these commands for a DMG you downloaded from this repository's Releases page.

## Windows notes

The Windows build is self-contained and includes Qt, FFmpeg, libopenmpt, Game Music Emu, libsidplayfp and the Furnace engine. Windows SmartScreen may warn about an unrecognized publisher the first time you run it; choose **More info → Run anyway** if you downloaded it from this repository's Releases page.

## Linux notes

The AppImage bundles Qt 6.8 and all codec libraries. It is built on Ubuntu 22.04, so it requires glibc 2.35 or newer (for example Ubuntu 22.04+, Debian 12+, Fedora 36+). The depth gadget and saved window positions work through X11/XWayland; set `HIPPO_NATIVE_WAYLAND=1` to force native Wayland.

## Codec credits

Modern audio formats (MP3, AAC/M4A, FLAC, Ogg Vorbis, Opus, WAV and others) are decoded by **Qt Multimedia** with its **FFmpeg** backend. Tracker modules use **libopenmpt**, console chiptunes use **Game Music Emu**, SID tunes use **libsidplayfp** with reSIDfp, and DMF/FTM files use the embedded **Furnace** engine. See [NOTICE.md](https://github.com/Trez-zerT/hippoplayer-multiplatform/blob/main/NOTICE.md) for details.

See [GUIDE.md](https://github.com/Trez-zerT/hippoplayer-multiplatform/blob/main/GUIDE.md) for controls, supported formats and build instructions.
