#!/usr/bin/env bash
# Bundle Qt and third-party dylibs into HippoPlayer.app and create a DMG.
# Run on macOS after configuring and building with CMAKE_BUILD_TYPE=Release.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD_DIR="${1:-$ROOT/build}"
VERSION="${HIPPO_VERSION:-$(sed -nE 's/^project\(HippoPlayer VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")}"
APP="$BUILD_DIR/HippoPlayer.app"
QT_PREFIX="${QT_PREFIX:-$(brew --prefix qt)}"
MACDEPLOYQT="${MACDEPLOYQT:-$QT_PREFIX/bin/macdeployqt}"
BREW_PREFIX="${HOMEBREW_PREFIX:-$(brew --prefix)}"

if [ ! -d "$APP" ]; then
    echo "Build HippoPlayer first: $APP not found" >&2
    exit 1
fi

# Copy Qt frameworks, platform/image/multimedia plugins and non-system dylibs
# (libopenmpt, libgme, libarchive, libsidplayfp, FFmpeg, ...) into the bundle.
"$MACDEPLOYQT" "$APP" -always-overwrite -verbose=1 -libpath="$BREW_PREFIX/lib"

# Fail if any Mach-O file still points at Homebrew by absolute path.
STRAY="$(find "$APP" -type f -print0 | while IFS= read -r -d '' file; do
    if file "$file" | grep -q 'Mach-O'; then
        otool -L "$file" | tail -n +2 | awk '{print $1}'
    fi
done | grep -E "^($BREW_PREFIX|/opt/homebrew|/usr/local/opt|/usr/local/Cellar)" | sort -u || true)"
if [ -n "$STRAY" ]; then
    echo "HippoPlayer still references libraries outside the app bundle:" >&2
    echo "$STRAY" >&2
    exit 1
fi

# Release builds are ad-hoc signed. They are not notarized, so macOS Gatekeeper
# needs the user's approval on first launch; GUIDE.md documents this.
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

case "$(uname -m)" in
    arm64) ARCH_LABEL="arm64" ;;
    x86_64) ARCH_LABEL="x86_64" ;;
    *) ARCH_LABEL="$(uname -m)" ;;
esac

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
cp -R "$APP" "$STAGE/HippoPlayer.app"
ln -s /Applications "$STAGE/Applications"

OUTPUT="$BUILD_DIR/HippoPlayer-${VERSION}-macOS-${ARCH_LABEL}.dmg"
rm -f "$OUTPUT"
hdiutil create -volname "HippoPlayer ${VERSION}" -srcfolder "$STAGE" -ov -format UDZO "$OUTPUT"

# Verify the bundled executable loads its libraries and starts without
# inheriting Homebrew or Qt paths from the build machine.
env -u DYLD_LIBRARY_PATH -u DYLD_FRAMEWORK_PATH -u QT_PLUGIN_PATH \
    "$APP/Contents/MacOS/HippoPlayer" --version
echo "Created $OUTPUT"
