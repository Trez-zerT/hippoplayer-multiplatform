#!/usr/bin/env bash
# Build libprojectM 4.1.8 from source and fetch the classic preset/texture packs.
# Used by the Linux and macOS release builds; Windows uses the MSYS2 package.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PREFIX="${1:-$ROOT/build/projectm-deps}"
PRESET_DIR="${2:-$ROOT/build/projectm-data}"
WORK="${3:-$ROOT/build/projectm-work}"
CMAKE="${CMAKE:-cmake}"
JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

PROJECTM_URL="https://github.com/projectM-visualizer/projectm/archive/refs/tags/v4.1.8.tar.gz"
PROJECTM_SHA="885134837a50123517e1936549024eaad461e16a984c5f9eb0f6aad74e5133c6"
EVAL_URL="https://github.com/projectM-visualizer/projectm-eval/archive/e8c311e86f4d8c082e96e02b6a33525034eee6d4.tar.gz"
EVAL_SHA="9e22b6d5bbbf2af9383d3f19bb6ef4956289cfa1608fefcadf149eb3180e4918"

sha256_file() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | awk '{print $1}'
    else
        shasum -a 256 "$1" | awk '{print $1}'
    fi
}

fetch() {
    local url="$1" sha="$2" file="$WORK/$3"
    if [ ! -f "$file" ] || [ "$(sha256_file "$file")" != "$sha" ]; then
        echo "Downloading $3..."
        curl -fL --retry 3 --silent --show-error "$url" -o "$file"
        if [ "$(sha256_file "$file")" != "$sha" ]; then
            echo "Checksum mismatch for $3" >&2
            exit 1
        fi
    fi
}

mkdir -p "$PREFIX" "$WORK"
PREFIX="$(cd "$PREFIX" && pwd)"
WORK="$(cd "$WORK" && pwd)"
fetch "$PROJECTM_URL" "$PROJECTM_SHA" "projectm-4.1.8.tar.gz"
fetch "$EVAL_URL" "$EVAL_SHA" "projectm-eval.tar.gz"

SRC="$WORK/projectm-4.1.8"
EVAL_SRC="$WORK/projectm-eval-e8c311e86f4d8c082e96e02b6a33525034eee6d4"
[ -d "$SRC" ] || tar -xzf "$WORK/projectm-4.1.8.tar.gz" -C "$WORK"
[ -d "$EVAL_SRC" ] || tar -xzf "$WORK/projectm-eval.tar.gz" -C "$WORK"

rm -rf "$SRC/vendor/projectm-eval"
mkdir -p "$SRC/vendor/projectm-eval"
cp -a "$EVAL_SRC/." "$SRC/vendor/projectm-eval/"

# Keep projectM's final composite pass in the framebuffer bound by the host
# (Qt's defaultFramebufferObject may differ from 0 on macOS/layer-backed views).
python3 - "$SRC/src/libprojectM/ProjectM.cpp" <<'PY'
import sys
path = sys.argv[1]
text = open(path, encoding="utf-8").read()
if "drawFramebuffer" not in text:
    text = text.replace(
        "void ProjectM::RenderFrame()\n{\n",
        "void ProjectM::RenderFrame()\n{\n"
        "    GLint drawFramebuffer = 0;\n"
        "    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);\n\n",
        1,
    )
    text = text.replace(
        "    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);\n"
        "    glViewport(0, 0, renderContext.viewportSizeX, renderContext.viewportSizeY);",
        "    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFramebuffer));\n"
        "    glViewport(0, 0, renderContext.viewportSizeX, renderContext.viewportSizeY);",
        1,
    )
    open(path, "w", encoding="utf-8").write(text)
PY

BUILD="$WORK/build-projectm"
CMAKE_ARGS=(
    -S "$SRC"
    -B "$BUILD"
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_INSTALL_PREFIX="$PREFIX"
    -DCMAKE_INSTALL_LIBDIR=lib
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    -DBUILD_SHARED_LIBS=ON
    -DENABLE_PLAYLIST=OFF
    -DENABLE_SDL_UI=OFF
    -DENABLE_SYSTEM_GLM=OFF
    -DENABLE_SYSTEM_PROJECTM_EVAL=OFF
    -DBUILD_TESTING=OFF
    -DBUILD_DOCS=OFF
    -DBUILD_BENCHMARKS=OFF
    -DBUILD_NS_EEL_SHIM=OFF
)
if command -v ninja >/dev/null 2>&1; then
    CMAKE_ARGS+=(-G Ninja)
fi
if [ "$(uname -s)" = "Darwin" ]; then
    CMAKE_ARGS+=(
        -DCMAKE_OSX_ARCHITECTURES="${MACOS_ARCH:-$(uname -m)}"
        -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}"
    )
fi

rm -rf "$BUILD"
"$CMAKE" "${CMAKE_ARGS[@]}"
"$CMAKE" --build "$BUILD" --parallel "$JOBS"
"$CMAKE" --install "$BUILD"

bash "$ROOT/packaging/projectm/fetch-presets.sh" "$PRESET_DIR" "$WORK"
echo "libprojectM installed in $PREFIX"
