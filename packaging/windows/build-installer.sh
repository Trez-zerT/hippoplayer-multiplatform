#!/usr/bin/env bash
# Build the Windows installer from the portable folder produced by package.sh.
# Run inside an MSYS2 UCRT64 shell with Inno Setup 6 installed.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD_DIR="${1:-$ROOT/build}"
if [ ! -d "$BUILD_DIR" ]; then
    echo "Build directory not found: $BUILD_DIR" >&2
    exit 1
fi
BUILD_DIR="$(cd "$BUILD_DIR" && pwd)"
VERSION="${HIPPO_VERSION:-$(sed -nE 's/^project\(HippoPlayer VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")}"
DIST="$BUILD_DIR/dist/HippoPlayer"
OUTPUT="$BUILD_DIR/HippoPlayer-${VERSION}-windows-x64-setup.exe"

if [ ! -f "$DIST/HippoPlayer.exe" ] || [ ! -d "$DIST/app" ]; then
    echo "Portable folder not found at $DIST; run packaging/windows/package.sh first" >&2
    exit 1
fi

ISCC="${ISCC:-}"
if [ -z "$ISCC" ]; then
    for candidate in \
        "$(command -v iscc 2>/dev/null || true)" \
        "$(command -v iscc.exe 2>/dev/null || true)" \
        "/c/Program Files/Inno Setup 7/ISCC.exe" \
        "/c/Program Files (x86)/Inno Setup 7/ISCC.exe" \
        "/c/Program Files/Inno Setup 6/ISCC.exe" \
        "/c/Program Files (x86)/Inno Setup 6/ISCC.exe"; do
        if [ -n "$candidate" ] && [ -x "$candidate" ]; then
            ISCC="$candidate"
            break
        fi
    done
fi
if [ -z "$ISCC" ] || [ ! -x "$ISCC" ]; then
    echo "ISCC.exe not found; install Inno Setup 6 or set ISCC" >&2
    exit 1
fi

native_path() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -w "$1"
    else
        printf '%s' "$1"
    fi
}

rm -f "$OUTPUT"
# Prevent MSYS2 from converting Inno's /D... compiler switches into paths.
MSYS2_ARG_CONV_EXCL="*" "$ISCC" \
    "/DMyAppVersion=$VERSION" \
    "/DSourceDir=$(native_path "$DIST")" \
    "/DOutputDir=$(native_path "$BUILD_DIR")" \
    "$(native_path "$ROOT/packaging/windows/installer.iss")"
if [ ! -f "$OUTPUT" ]; then
    echo "Installer was not created: $OUTPUT" >&2
    exit 1
fi
bash "$ROOT/packaging/windows/sign.sh" "$OUTPUT"
echo "Created $OUTPUT"
