# Supported formats

| Family | Support in release packages |
|---|---|
| Modern audio | MP3, AAC/M4A, FLAC, WAV, Ogg Vorbis, Opus and other formats supported by Qt Multimedia's FFmpeg backend |
| Tracker modules | MOD (including `mod.name`), XM, S3M, IT, X-Tracker DMF, OctaMED (`.med`, `.mmd0`–`.mmd3`) and Oktalyzer (`.okt`, `.okta`, or an `OKTASONG` signature). These use libopenmpt with PatternScope and per-channel meters. |
| Furnace engine | DefleMask DMF, FamiTracker and Dn-FamiTracker FTM, and native `.fur` modules. Raw and zlib-compressed modules are supported, with seeking and waveform/spectrum scopes. PatternScope is unavailable for these files. |
| Console chiptunes | NSF, NSFE, SPC, GBS, VGM, AY, SAP, KSS, GYM and HES through Game Music Emu |
| Commodore 64 | SID and RealSID (`.sid`, `.rsid`), C64 Sidplayer `.mus`, and Stereo Sidplayer `.mus` with a companion `.str` |
| Playlists | Import M3U, M3U8 and PLS; export M3U. Entry metadata is retained where available. |
| Online media | Search songs, albums and playlists with yt-dlp, cache audio locally before playback, and save selected tracks using the original best audio stream (usually M4A/AAC, with metadata embedded via FFmpeg when available). Requires a network connection and the auto-installed yt-dlp + QuickJS binaries. |

### SID and Sidplayer

SID tunes cannot be seeked. The local HVSC Songlengths database supplies lengths where available. A Stereo Sidplayer tune loads its `.str` when present. Modland fetches both files for a complete stereo pair. When saving a pair, choose a `.mus` name whose companion `.str` does not already exist.

### Experimental local builds

The standard packages do not ship the experimental MSX, FAC SoundTracker 2, or Doom/DMX backends. See [BUILDING.md](BUILDING.md#source-build) for source options.

- **libkss:** Adds MSX MGSDRV (`.mgs`), MoonBlaster (`.mbm` without external banks), MuSICA (`.bgm`), FM-enabled KSS and some non-looping AY-only VGM/VGZ. Tracks stop at the driver's end signal or fade after two loops or five minutes. Seeking is unavailable.
- **FAC SoundTracker 2:** Supports BLOAD images with the external `FST2.BIN` replay driver. External sample kits and other FAC variants are unsupported.
- **libADLMIDI:** Adds Doom/DMX `.mus`. This is a separate format from C64 Sidplayer `.mus`.

TFMX, AHX, MVS Tracker, Nick Jones Ad Lib MUS and Karl Morton MUS are not supported.
