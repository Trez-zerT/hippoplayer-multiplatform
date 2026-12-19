#!/usr/bin/env bash
# Build a portable Windows folder and ZIP. Run inside an MSYS2 UCRT64 shell
# after configuring and building with CMAKE_BUILD_TYPE=Release.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD_DIR="${1:-$ROOT/build}"
if [ ! -d "$BUILD_DIR" ]; then
    echo "Build directory not found: $BUILD_DIR" >&2
    exit 1
fi
BUILD_DIR="$(cd "$BUILD_DIR" && pwd)"
CMAKE="${CMAKE:-cmake}"
VERSION="${HIPPO_VERSION:-$(sed -nE 's/^project\(HippoPlayer VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")}"
DIST_ROOT="$BUILD_DIR/dist"
DIST="$DIST_ROOT/HippoPlayer"
OUTPUT="$BUILD_DIR/HippoPlayer-${VERSION}-windows-x64.zip"

if [ ! -f "$BUILD_DIR/HippoPlayer.exe" ]; then
    echo "Build HippoPlayer first: $BUILD_DIR/HippoPlayer.exe not found" >&2
    exit 1
fi

WINDEPLOYQT="${WINDEPLOYQT:-$(command -v windeployqt6 || command -v windeployqt || true)}"
if [ -z "$WINDEPLOYQT" ]; then
    echo "windeployqt was not found in PATH" >&2
    exit 1
fi

rm -rf "$DIST"
mkdir -p "$DIST"
"$CMAKE" --install "$BUILD_DIR" --prefix "$DIST"

"$WINDEPLOYQT" --release --no-translations --compiler-runtime \
    --dir "$DIST" "$DIST/HippoPlayer.exe"

# Qt looks in the executable directory by default, but an explicit qt.conf
# prevents a build-machine MSYS2 prefix from leaking into end-user installs.
cat > "$DIST/qt.conf" <<'EOF'
[Paths]
Prefix = .
Plugins = .
Translations = .
EOF

# windeployqt copies Qt and its direct dependencies. Pull in the remaining
# UCRT64 runtime DLLs (libopenmpt, libgme, libarchive, libsidplayfp, FFmpeg,
# compiler runtime, ...) by repeatedly walking the dependency graph.
MINGW_BIN="$(cygpath -u "$(dirname "$(command -v gcc)")")/"
copy_dependencies() {
    local changed=1
    while [ "$changed" -eq 1 ]; do
        changed=0
        while IFS= read -r dll; do
            [ -n "$dll" ] || continue
            local name
            name="$(basename "$dll")"
            if [ ! -f "$DIST/$name" ]; then
                cp "$dll" "$DIST/$name"
                changed=1
            fi
        done < <(
            find "$DIST" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0 |
                xargs -0 ldd 2>/dev/null |
                awk -v root="$MINGW_BIN" '
                    index($0, "=> " root) { print $3; next }
                    index($0, root) == 1 { print $1 }
                ' |
                sort -u
        )
    done
}
copy_dependencies

# Check that the packaged executable can load every DLL (no MSYS2 shell needed
# at runtime). GUI-subsystem binaries may not print to the terminal, so the
# process exit status is the meaningful check. A timeout also prevents a
# missing-DLL message box from hanging a non-interactive build.
MISSING="$(find "$DIST" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0 |
    xargs -0 ldd 2>/dev/null | grep 'not found' || true)"
if [ -n "$MISSING" ]; then
    echo "Packaged binaries have unresolved DLL dependencies:" >&2
    echo "$MISSING" >&2
    exit 1
fi
timeout 20 "$DIST/HippoPlayer.exe" --version

rm -f "$OUTPUT"
(cd "$DIST_ROOT" && zip -qr9 "$OUTPUT" HippoPlayer)
echo "Created $OUTPUT"
