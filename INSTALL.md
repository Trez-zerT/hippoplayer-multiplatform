# Install HippoPlayer

Download the package for your system from [GitHub Releases](https://github.com/Trez-zerT/hippoplayer-multiplatform/releases). To build or install from source, see [BUILDING.md](BUILDING.md).

## Linux (AppImage)

**Gear Lever is the recommended way to install HippoPlayer on Linux.** It integrates the AppImage into your desktop menu and keeps it up to date when a new stable release is published. Install Gear Lever from your distribution's package manager or [Flathub](https://flathub.org/apps/it.mijorus.gearlever).

| System | Download | Requirement |
|---|---|---|
| x86_64 | `HippoPlayer-<version>-linux-x86_64.AppImage` | glibc 2.35+ (Ubuntu 22.04+, Debian 12+, Fedora 36+) |
| ARM64, including Raspberry Pi 4 and 5 | `HippoPlayer-<version>-linux-aarch64.AppImage` | 64-bit OS with glibc 2.38+ (Raspberry Pi OS Trixie, Debian 13+, Ubuntu 24.04+) |

### Install with Gear Lever

1. Download the AppImage for your architecture and open it in Gear Lever to integrate it.
2. Open HippoPlayer's **Update management** settings in Gear Lever.
3. Set **Source** to **Github**, then fill in:

   | Field | Value |
   |---|---|
   | **Username/Repo** | `Trez-zerT/hippoplayer-multiplatform` |
   | **Release file name** | `HippoPlayer-*-linux-x86_64.AppImage` for x86_64, or `HippoPlayer-*-linux-aarch64.AppImage` for ARM64 |

4. Choose **Save**. Leave **Allow pre-releases** off to follow stable releases only.

The `*` in the release filename matches the changing version number. Gear Lever checks for a newer release and can download and update the integrated AppImage for you.

### Manual install

Make the file executable and run it. Replace the filename below with the one you downloaded.

```sh
chmod +x HippoPlayer-1.1.4-linux-x86_64.AppImage
./HippoPlayer-1.1.4-linux-x86_64.AppImage
```

The AppImage is self-contained. If your system lacks FUSE 2, run it with `--appimage-extract-and-run`. To update, download the newer release from GitHub Releases and replace the old AppImage; the release file name's version changes. Manual installs can enable the optional update notice in **Preferences → Updates**, which links to the latest release.

## macOS (DMG or PKG)

Download `HippoPlayer-<version>-macOS-arm64.dmg` or `.pkg` for Apple Silicon, or the `x86_64` variant for Intel. The DMG lets you drag **HippoPlayer** into **Applications**; the PKG installs it into **Applications** with the standard macOS administrator authentication prompt. The app requires macOS 14 or newer.

The app and PKG are ad-hoc signed and not notarized. When an update is available, HippoPlayer shows a non-blocking notice and can download the matching PKG or display a copy-ready `xattr` command for DMG installs. If Gatekeeper blocks a manually downloaded PKG or DMG, right-click it and choose **Open**, or use **System Settings → Privacy & Security → Open Anyway**.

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

## Windows (installer or portable ZIP)

The installer `HippoPlayer-<version>-windows-x64-setup.exe` is recommended. It defaults to a per-user installation without elevation, offers an all-users installation into **Program Files**, and lets you choose the installation folder. It adds Start Menu and optional desktop shortcuts, optional playlist file associations and an uninstaller. Installed copies can check GitHub Releases in the background and install verified updates after you confirm.

The portable `HippoPlayer-<version>-windows-x64.zip` remains available: extract the entire archive and run the **HippoPlayer.exe** at the top level. Keep the whole folder together. Portable copies can download a newer ZIP after an update notification, but do not modify the current folder.

If SmartScreen warns that the unsigned installer or app is unrecognized, choose **More info → Run anyway** for the file downloaded from the Releases page.
