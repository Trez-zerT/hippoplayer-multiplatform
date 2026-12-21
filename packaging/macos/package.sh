#!/usr/bin/env bash
# Bundle Qt into HippoPlayer.app, ad-hoc sign it and create a DMG.
# Run on macOS after packaging/macos/build-deps.sh and a Release build.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD_DIR="${1:-$ROOT/build}"
if [ ! -d "$BUILD_DIR" ]; then
    echo "Build directory not found: $BUILD_DIR" >&2
    exit 1
fi
BUILD_DIR="$(cd "$BUILD_DIR" && pwd)"
VERSION="${HIPPO_VERSION:-$(sed -nE 's/^project\(HippoPlayer VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")}"
APP="$BUILD_DIR/HippoPlayer.app"
QT_PREFIX="${QT_PREFIX:-${QT_ROOT_DIR:-$(brew --prefix qt 2>/dev/null || true)}}"
MACDEPLOYQT="${MACDEPLOYQT:-$QT_PREFIX/bin/macdeployqt}"

if [ ! -d "$APP" ]; then
    echo "Build HippoPlayer first: $APP not found" >&2
    exit 1
fi
if [ ! -x "$MACDEPLOYQT" ]; then
    echo "macdeployqt not found: $MACDEPLOYQT (set QT_PREFIX or QT_ROOT_DIR)" >&2
    exit 1
fi

# Copy Qt frameworks, platform/image/multimedia plugins, Qt's bundled FFmpeg
# dylibs and the locally built libsidplayfp dylib into the bundle. The other
# third-party support libraries are static.
"$MACDEPLOYQT" "$APP" -always-overwrite -verbose=1

# Fail if any Mach-O file still points at a non-system path outside the bundle.
STRAY="$(find "$APP" -type f -print0 | while IFS= read -r -d '' file; do
    if file "$file" | grep -q 'Mach-O'; then
        # Load commands are indented; file headers (including the second
        # header of a universal binary) are not.
        otool -L "$file" | awk '/^[[:space:]]/ {print $1}'
    fi
done | grep '^/' | grep -vE '^/(System|usr/lib|Library/Apple)/' | sort -u || true)"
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
for attempt in 1 2 3 4 5; do
    rm -f "$OUTPUT"
    if hdiutil create -volname "HippoPlayer ${VERSION}" -srcfolder "$STAGE" -ov -format UDZO "$OUTPUT"; then
        break
    fi
    if [ "$attempt" = 5 ]; then
        echo "hdiutil failed after $attempt attempts" >&2
        exit 1
    fi
    sleep 5
done

# Verify the bundled executable loads its libraries and starts without
# inheriting Qt or library paths from the build machine.
env -u DYLD_LIBRARY_PATH -u DYLD_FRAMEWORK_PATH -u QT_PLUGIN_PATH \
    "$APP/Contents/MacOS/HippoPlayer" --version
echo "Created $OUTPUT"
