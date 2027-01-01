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
APP="$DIST/app"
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
mkdir -p "$APP"
"$CMAKE" --install "$BUILD_DIR" --prefix "$APP"

mkdir -p "$DIST/resources" "$DIST/licenses" "$DIST/plugins"
for asset in Topaz_a1200_v1.0.raw hippo.png hippo-blue.png; do
    [ ! -f "$APP/$asset" ] || mv "$APP/$asset" "$DIST/resources/"
done
if [ -d "$APP/licenses" ]; then
    mv "$APP/licenses/"* "$DIST/licenses/" 2>/dev/null || true
    rmdir "$APP/licenses"
fi
if [ -d "$APP/visualizers" ]; then
    mv "$APP/visualizers" "$DIST/resources/visualizers"
fi

"$WINDEPLOYQT" --release --no-translations --compiler-runtime \
    --dir "$APP" "$APP/HippoPlayer.exe"

# Qt looks in the executable directory by default, but an explicit qt.conf
# points the relocated layout at plugins/resources outside app/.
cat > "$APP/qt.conf" <<'EOF'
[Paths]
Prefix = ..
Plugins = plugins
Translations = translations
EOF

for dir in platforms styles imageformats multimedia iconengines networkinformation tls generic; do
    if [ -d "$APP/$dir" ]; then
        mv "$APP/$dir" "$DIST/plugins/"
    fi
done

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
            if [ ! -f "$APP/$name" ]; then
                cp "$dll" "$APP/$name"
                changed=1
            fi
        done < <(
            find "$APP" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0 |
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

pacman -Q mingw-w64-ucrt-x86_64-{libprojectm,glew}
for file in "$APP/libprojectM-4-4.dll" "$APP/glew32.dll" \
            "$DIST/plugins/platforms/qwindows.dll" "$DIST/resources/visualizers/projectm/presets"; do
    if [ ! -e "$file" ]; then
        echo "Missing portable dependency: $file" >&2
        exit 1
    fi
done
for binary in "$APP/HippoPlayer.exe" "$APP/libprojectM-4-4.dll"; do
    echo "Checking GLEW import: $binary"
    objdump -p "$binary" | grep -iE 'DLL Name: glew32\.dll'
done

# Check that the packaged executable can load every DLL (no MSYS2 shell needed
# at runtime). GUI-subsystem binaries may not print to the terminal, so the
# process exit status is the meaningful check. A timeout also prevents a
# missing-DLL message box from hanging a non-interactive build.
MISSING="$(find "$APP" -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0 |
    xargs -0 ldd 2>/dev/null | grep 'not found' || true)"
if [ -n "$MISSING" ]; then
    echo "Packaged binaries have unresolved DLL dependencies:" >&2
    echo "$MISSING" >&2
    exit 1
fi

# Small root launcher keeps the visible folder tidy while the real executable
# and its DLLs stay together in app/ for the Windows loader.
windres "$ROOT/packaging/windows/launcher.rc" -O coff -o "$BUILD_DIR/launcher.res.o"
g++ -O2 -municode -mwindows -static "$ROOT/packaging/windows/launcher.cpp" \
    "$BUILD_DIR/launcher.res.o" -o "$DIST/HippoPlayer.exe" -lshell32

cat > "$DIST/README.txt" <<'EOF'
HippoPlayer portable for Windows

Run HippoPlayer.exe to start the player.
The application and its libraries live in app/, Qt plugins in plugins/,
runtime assets in resources/ and licenses in licenses/.
Your music, playlists and settings are not stored inside this folder.
EOF

# Optional Authenticode signing before the ZIP and installer are created.
bash "$ROOT/packaging/windows/sign.sh" "$APP/HippoPlayer.exe" "$DIST/HippoPlayer.exe"

timeout 20 "$APP/HippoPlayer.exe" --version
timeout 20 "$DIST/HippoPlayer.exe" --version
# Exercise the real root launcher and a full Qt window startup on the build agent.
timeout 30 "$DIST/HippoPlayer.exe" --startup-smoke

rm -f "$OUTPUT"
(cd "$DIST_ROOT" && zip -qr9 "$OUTPUT" HippoPlayer)
echo "Created $OUTPUT"
