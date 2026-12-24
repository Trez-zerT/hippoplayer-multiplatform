# Install HippoPlayer

Download the package for your system from [GitHub Releases](https://github.com/Trez-zerT/hippoplayer-multiplatform/releases). To build or install from source, see [BUILDING.md](BUILDING.md).

## Linux (AppImage)

| System | Download | Requirement |
|---|---|---|
| x86_64 | `HippoPlayer-<version>-linux-x86_64.AppImage` | glibc 2.35+ (Ubuntu 22.04+, Debian 12+, Fedora 36+) |
| ARM64, including Raspberry Pi 4 and 5 | `HippoPlayer-<version>-linux-aarch64.AppImage` | 64-bit OS with glibc 2.38+ (Raspberry Pi OS Trixie, Debian 13+, Ubuntu 24.04+) |

Make the file executable and run it. Replace the filename below with the one you downloaded.

```sh
chmod +x HippoPlayer-1.1.4-linux-x86_64.AppImage
./HippoPlayer-1.1.4-linux-x86_64.AppImage
```

The AppImage is self-contained. If your system lacks FUSE 2, run it with `--appimage-extract-and-run`. AppImageLauncher or Gear Lever can add it to your desktop menu.

## macOS (DMG)

Download `HippoPlayer-<version>-macOS-arm64.dmg` for Apple Silicon or `HippoPlayer-<version>-macOS-x86_64.dmg` for Intel. Open the DMG and drag **HippoPlayer** into **Applications**. The app requires macOS 14 or newer.

The app is ad-hoc signed and not notarized. If Gatekeeper blocks it:

1. Try to open HippoPlayer, then close the warning.
2. Go to **System Settings → Privacy & Security → Open Anyway** and confirm.
3. If macOS still blocks it, verify the signature and remove the quarantine flag for the copy downloaded from this repository's Releases page:

   ```sh
   codesign --verify --deep --strict /Applications/HippoPlayer.app
   xattr -dr com.apple.quarantine /Applications/HippoPlayer.app
   open /Applications/HippoPlayer.app
   ```

   Adjust the path if you installed the app elsewhere.

## Windows (portable ZIP)

Download `HippoPlayer-<version>-windows-x64.zip`, extract the entire archive and run the **HippoPlayer.exe** at the top level. Keep the whole folder together when moving or updating it. No installer is needed.

If SmartScreen warns that the unsigned app is unrecognized, choose **More info → Run anyway** for the copy downloaded from the Releases page.
