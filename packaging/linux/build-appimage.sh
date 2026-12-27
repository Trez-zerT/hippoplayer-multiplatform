#!/usr/bin/env bash
# Build a self-contained HippoPlayer AppImage from an existing build directory.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
CMAKE="${CMAKE:-cmake}"
VERSION="${HIPPO_VERSION:-$(sed -nE 's/^project\(HippoPlayer VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")}"
RAW_ARCH="${APPIMAGE_ARCH:-$(uname -m)}"
case "$RAW_ARCH" in
    x86_64|amd64) ARCH=x86_64 ;;
    aarch64|arm64) ARCH=aarch64 ;;
    armhf|armv7l) ARCH=armhf ;;
    *)
        echo "Unsupported AppImage architecture: $RAW_ARCH" >&2
        exit 1
        ;;
esac
DEPLOY_ARCH="$ARCH"
DIST="$BUILD_DIR/appimage"
APPDIR="$DIST/HippoPlayer.AppDir"
TOOLS="${LINUXDEPLOY_TOOLS:-$BUILD_DIR/tools}"
LINUXDEPLOY_TAG="1-alpha-20251107-1"
QT_PLUGIN_TAG="1-alpha-20250213-1"

if [ ! -x "$BUILD_DIR/hippo" ]; then
    echo "Build HippoPlayer first: $BUILD_DIR/hippo not found" >&2
    exit 1
fi

fetch() {
    local url="$1" output="$2"
    if [ ! -x "$output" ]; then
        echo "Downloading $(basename "$output")..."
        curl -fL --retry 3 --silent --show-error "$url" -o "$output"
        chmod +x "$output"
    fi
}

mkdir -p "$TOOLS" "$DIST"
fetch "https://github.com/linuxdeploy/linuxdeploy/releases/download/$LINUXDEPLOY_TAG/linuxdeploy-${DEPLOY_ARCH}.AppImage" \
      "$TOOLS/linuxdeploy-${DEPLOY_ARCH}.AppImage"
fetch "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/$QT_PLUGIN_TAG/linuxdeploy-plugin-qt-${DEPLOY_ARCH}.AppImage" \
      "$TOOLS/linuxdeploy-plugin-qt-${DEPLOY_ARCH}.AppImage"
ln -sf "linuxdeploy-plugin-qt-${DEPLOY_ARCH}.AppImage" "$TOOLS/linuxdeploy-plugin-qt"

rm -rf "$APPDIR"
"$CMAKE" --install "$BUILD_DIR" --prefix "$APPDIR/usr"

# libprojectM is built locally and is not installed into a system prefix.
# Copy its shared library into the AppDir and make it discoverable by ldd
# while linuxdeploy resolves the executable's remaining dependencies.
PROJECTM_PREFIX="${PROJECTM_PREFIX:-$BUILD_DIR/projectm-deps}"
PROJECTM_LIB_DIR="${PROJECTM_LIB_DIR:-$PROJECTM_PREFIX/lib}"
if [ -d "$PROJECTM_LIB_DIR" ] && compgen -G "$PROJECTM_LIB_DIR/libprojectM-4.so*" >/dev/null; then
    mkdir -p "$APPDIR/usr/lib"
    cp -L "$PROJECTM_LIB_DIR"/libprojectM-4.so* "$APPDIR/usr/lib/"
fi
if [ ! -d "$APPDIR/usr/share/hippoplayer/visualizers/projectm/presets" ]; then
    echo "projectM presets were not installed into the AppDir" >&2
    exit 1
fi

# linuxdeploy downloads and runs its Qt plugin as a separate AppImage. Extract
# both instead of depending on FUSE being available on build machines.
export APPIMAGE_EXTRACT_AND_RUN=1
export PATH="$TOOLS:$PATH"
export ARCH="$DEPLOY_ARCH"
export VERSION="$VERSION"
# The bundled strip from older linuxdeploy releases cannot handle newer ELF
# relocation sections (e.g. .relr.dyn), so leave libraries unstripped.
export NO_STRIP=1
# Qt 6.10 uses a single Wayland platform plugin. Ask linuxdeploy-plugin-qt
# to deploy the associated shell and EGL integration plugins as well.
export EXTRA_PLATFORM_PLUGINS="${EXTRA_PLATFORM_PLUGINS:-libqwayland.so}"
export EXTRA_QT_MODULES="waylandcompositor${EXTRA_QT_MODULES:+;$EXTRA_QT_MODULES}"

rm -f "$DIST"/*.AppImage
(
    cd "$DIST"
    if [ -d "$PROJECTM_LIB_DIR" ]; then
        export LD_LIBRARY_PATH="$PROJECTM_LIB_DIR${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    fi
    "$TOOLS/linuxdeploy-${DEPLOY_ARCH}.AppImage" \
        --appdir "$APPDIR" \
        --executable "$APPDIR/usr/bin/hippo" \
        --desktop-file "$APPDIR/usr/share/applications/hippoplayer.desktop" \
        --icon-file "$APPDIR/usr/share/icons/hicolor/256x256/apps/hippoplayer.png" \
        --plugin qt \
        --output appimage
)

if [ "${REQUIRE_WAYLAND_PLUGIN:-0}" = "1" ] &&
   { [ ! -f "$APPDIR/usr/plugins/platforms/libqwayland.so" ] ||
     [ ! -f "$APPDIR/usr/plugins/wayland-shell-integration/libxdg-shell.so" ] ||
     [ ! -f "$APPDIR/usr/plugins/wayland-graphics-integration-client/libqt-plugin-wayland-egl.so" ]; }; then
    echo "The Wayland platform, XDG shell, or EGL integration plugin was not bundled into the AppImage" >&2
    exit 1
fi
if ! find "$APPDIR/usr/lib" -maxdepth 1 -name 'libprojectM-4.so*' | grep -q .; then
    echo "libprojectM-4 was not bundled into the AppImage" >&2
    exit 1
fi

OUTPUT="$(find "$DIST" -maxdepth 1 -name '*.AppImage' -print | head -n 1)"
if [ -z "$OUTPUT" ]; then
    echo "linuxdeploy did not produce an AppImage" >&2
    exit 1
fi
FINAL="$DIST/HippoPlayer-${VERSION}-linux-${ARCH}.AppImage"
mv -f "$OUTPUT" "$FINAL"
chmod +x "$FINAL"

# Check that the bundled executable resolves and its Qt platform plugin loads
# without any system Qt installation being required.
"$FINAL" --appimage-extract-and-run --version
echo "Created $FINAL"
