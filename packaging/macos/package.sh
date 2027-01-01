#!/usr/bin/env bash
# Bundle Qt into HippoPlayer.app, ad-hoc sign it and create DMG and PKG installers.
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
# dylibs and the locally built libsidplayfp and projectM dylibs. The other
# third-party support libraries are static.
"$MACDEPLOYQT" "$APP" -always-overwrite -verbose=1

# macdeployqt rewrites install names. Compare Mach-O UUIDs, not file hashes,
# to verify the deployed dylib came from the patched dependency build.
PM_SOURCE="$(sed -n 's/^PROJECTM4:FILEPATH=//p' "$BUILD_DIR/CMakeCache.txt")"
PM_BUNDLED="$(find "$APP/Contents/Frameworks" -type f -name 'libprojectM-4*.dylib' -print -quit)"
if [[ "$PM_SOURCE" != "$BUILD_DIR"/projectm-deps/lib/* || -z "$PM_BUNDLED" ]]; then
    echo "Expected bundled projectM from build/projectm-deps, got '$PM_SOURCE' / '$PM_BUNDLED'" >&2
    exit 1
fi
otool -L "$APP/Contents/MacOS/HippoPlayer" | grep 'libprojectM-4'
SOURCE_UUID="$(dwarfdump --uuid "$PM_SOURCE" | awk '{print $2}')"
BUNDLE_UUID="$(dwarfdump --uuid "$PM_BUNDLED" | awk '{print $2}')"
if [[ -z "$SOURCE_UUID" || "$SOURCE_UUID" != "$BUNDLE_UUID" ]]; then
    echo "Deployed projectM does not match the patched build" >&2
    exit 1
fi
echo "Verified bundled projectM: $PM_BUNDLED ($BUNDLE_UUID)"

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
# needs the user's approval on first launch; INSTALL.md documents this.
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"

ARCH_LABEL="${MACOS_ARCH:-$(uname -m)}"
lipo "$APP/Contents/MacOS/HippoPlayer" -verify_arch "$ARCH_LABEL"
while IFS= read -r -d '' binary; do
    if file -b "$binary" | grep -q 'Mach-O'; then
        lipo "$binary" -verify_arch "$ARCH_LABEL"
    fi
done < <(find "$APP/Contents/Frameworks" "$APP/Contents/PlugIns" -type f -print0)
echo "Verified $ARCH_LABEL executable, frameworks and plugins"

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

# Unsigned PKG installer for authenticated installs and in-app updates. The
# postinstall clears Gatekeeper's quarantine flag from the installed app.
PKG_ROOT="$STAGE/pkgroot"
PKG_SCRIPTS="$STAGE/pkg-scripts"
rm -rf "$PKG_ROOT" "$PKG_SCRIPTS"
mkdir -p "$PKG_ROOT/Applications" "$PKG_SCRIPTS"
ditto "$APP" "$PKG_ROOT/Applications/HippoPlayer.app"
cat > "$PKG_SCRIPTS/postinstall" <<'SCRIPT'
#!/bin/sh
/usr/bin/xattr -dr com.apple.quarantine "/Applications/HippoPlayer.app" >/dev/null 2>&1 || true
exit 0
SCRIPT
chmod +x "$PKG_SCRIPTS/postinstall"
PKG_OUTPUT="$BUILD_DIR/HippoPlayer-${VERSION}-macOS-${ARCH_LABEL}.pkg"
COMPONENT_PLIST="$STAGE/component.plist"
cat > "$COMPONENT_PLIST" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
    <dict>
        <key>BundleIsRelocatable</key>
        <false/>
        <key>BundleIsVersionChecked</key>
        <true/>
        <key>BundleHasStrictIdentifier</key>
        <true/>
        <key>BundleOverwriteAction</key>
        <string>upgrade</string>
        <key>RootRelativeBundlePath</key>
        <string>Applications/HippoPlayer.app</string>
    </dict>
</array>
</plist>
PLIST
rm -f "$PKG_OUTPUT"
pkgbuild --root "$PKG_ROOT" \
    --component-plist "$COMPONENT_PLIST" \
    --identifier org.hippoplayer.hippoplayer \
    --version "$VERSION" \
    --install-location / \
    --scripts "$PKG_SCRIPTS" \
    "$PKG_OUTPUT"
if ! pkgutil --payload-files "$PKG_OUTPUT" | grep -q 'HippoPlayer.app/Contents/MacOS/HippoPlayer'; then
    echo "PKG payload is missing HippoPlayer.app/Contents/MacOS/HippoPlayer" >&2
    exit 1
fi

# Verify the bundled executable loads its libraries and starts without
# inheriting Qt or library paths from the build machine.
if [ "$ARCH_LABEL" = "$(uname -m)" ]; then
    env -u DYLD_LIBRARY_PATH -u DYLD_FRAMEWORK_PATH -u QT_PLUGIN_PATH \
        "$APP/Contents/MacOS/HippoPlayer" --version
else
    echo "Cross-built $ARCH_LABEL on $(uname -m); runtime testing requires the target Mac."
fi
shasum -a 256 "$OUTPUT"
echo "Created $OUTPUT"
shasum -a 256 "$PKG_OUTPUT"
echo "Created $PKG_OUTPUT"
