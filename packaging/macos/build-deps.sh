#!/usr/bin/env bash
# Build the non-Qt support libraries for the requested macOS architecture.
# libarchive, libopenmpt and Game Music Emu are static. libsidplayfp is a local
# shared dylib so its reSIDfp symbols do not collide with the copy embedded in
# Furnace when linking; macdeployqt bundles it into HippoPlayer.app. Building
# from source avoids Homebrew (which no longer publishes Intel macOS bottles).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PREFIX="${1:-$ROOT/build/macos-deps}"
ARCH="${MACOS_ARCH:-$(uname -m)}"
DEPLOY="${MACOSX_DEPLOYMENT_TARGET:-14.0}"
WORK="${DEPS_WORK_DIR:-${TMPDIR:-/tmp}/hippo-macos-deps}"
DOWNLOADS="$WORK/downloads"
JOBS="$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"
CMAKE="${CMAKE:-cmake}"

LIBARCHIVE_VERSION="3.8.11"
LIBARCHIVE_SHA="a3dc0872b1b39da34dc18ef1b944f0f11ffd37425d70ae04be679279f1cf43d2"
OPENMPT_VERSION="0.8.10"
OPENMPT_SHA="976d259288c40cd285771f77d09eff3d02514511d5677ecfcfb53be5013317e2"
GME_VERSION="0.6.6"
GME_SHA="26cc300d0259b694fa228502a51e5cda9c9897d6a82389fb93ce7a261511708d"
SIDPLAYFP_VERSION="2.16.1"
SIDPLAYFP_SHA="ace0f73c2ef8645ab069ce1b298b10e31e36af7b5996109983b2b67ad60ff3ca"

export MACOSX_DEPLOYMENT_TARGET="$DEPLOY"
export CFLAGS="-O2 -mmacosx-version-min=$DEPLOY"
export CXXFLAGS="-O2 -mmacosx-version-min=$DEPLOY"
export LDFLAGS="-mmacosx-version-min=$DEPLOY"

mkdir -p "$PREFIX" "$DOWNLOADS"
PREFIX="$(cd "$PREFIX" && pwd)"

fetch() {
    local url="$1" sha="$2" file="$DOWNLOADS/$3"
    if [ ! -f "$file" ] || ! echo "$sha  $file" | shasum -a 256 -c - >/dev/null 2>&1; then
        echo "Downloading $3..."
        curl -fL --retry 3 --silent --show-error "$url" -o "$file"
        echo "$sha  $file" | shasum -a 256 -c -
    fi
}

fetch "https://www.libarchive.org/downloads/libarchive-$LIBARCHIVE_VERSION.tar.xz" \
      "$LIBARCHIVE_SHA" "libarchive-$LIBARCHIVE_VERSION.tar.xz"
fetch "https://lib.openmpt.org/files/libopenmpt/src/libopenmpt-$OPENMPT_VERSION+release.autotools.tar.gz" \
      "$OPENMPT_SHA" "libopenmpt-$OPENMPT_VERSION.tar.gz"
fetch "https://github.com/libgme/game-music-emu/archive/refs/tags/$GME_VERSION.tar.gz" \
      "$GME_SHA" "game-music-emu-$GME_VERSION.tar.gz"
fetch "https://github.com/libsidplayfp/libsidplayfp/releases/download/v$SIDPLAYFP_VERSION/libsidplayfp-$SIDPLAYFP_VERSION.tar.gz" \
      "$SIDPLAYFP_SHA" "libsidplayfp-$SIDPLAYFP_VERSION.tar.gz"

LIBARCHIVE_SRC="$WORK/libarchive-$LIBARCHIVE_VERSION"
OPENMPT_SRC="$WORK/libopenmpt-$OPENMPT_VERSION+release.autotools"
GME_SRC="$WORK/game-music-emu-$GME_VERSION"
SIDPLAYFP_SRC="$WORK/libsidplayfp-$SIDPLAYFP_VERSION"

[ -d "$LIBARCHIVE_SRC" ] || tar -xJf "$DOWNLOADS/libarchive-$LIBARCHIVE_VERSION.tar.xz" -C "$WORK"
[ -d "$OPENMPT_SRC" ] || tar -xzf "$DOWNLOADS/libopenmpt-$OPENMPT_VERSION.tar.gz" -C "$WORK"
[ -d "$GME_SRC" ] || tar -xzf "$DOWNLOADS/game-music-emu-$GME_VERSION.tar.gz" -C "$WORK"
[ -d "$SIDPLAYFP_SRC" ] || tar -xzf "$DOWNLOADS/libsidplayfp-$SIDPLAYFP_VERSION.tar.gz" -C "$WORK"

COMMON_CMAKE=(
    -G Ninja
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_INSTALL_PREFIX="$PREFIX"
    -DCMAKE_INSTALL_LIBDIR=lib
    -DCMAKE_OSX_ARCHITECTURES="$ARCH"
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$DEPLOY"
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5
)

echo "Building static libarchive $LIBARCHIVE_VERSION ($ARCH)..."
rm -rf "$WORK/build-libarchive"
"$CMAKE" -S "$LIBARCHIVE_SRC" -B "$WORK/build-libarchive" "${COMMON_CMAKE[@]}" \
    -DBUILD_SHARED_LIBS=OFF \
    -DENABLE_ZLIB=ON -DENABLE_BZip2=OFF -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF \
    -DENABLE_LZ4=OFF -DENABLE_LZO=OFF -DENABLE_OPENSSL=OFF -DENABLE_MBEDTLS=OFF \
    -DENABLE_NETTLE=OFF -DENABLE_MD=OFF -DENABLE_LIBB2=OFF -DENABLE_LIBXML2=OFF \
    -DENABLE_BSDXML=OFF -DENABLE_EXPAT=OFF -DENABLE_WIN32_XMLLITE=OFF \
    -DENABLE_CNG=OFF -DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF \
    -DENABLE_ICONV=OFF -DENABLE_ACL=OFF -DENABLE_XATTR=OFF -DENABLE_LIBGCC=OFF \
    -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF \
    -DENABLE_TEST=OFF -DENABLE_COVERAGE=OFF -DENABLE_WERROR=OFF -DENABLE_INSTALL=ON \
    -DBUILD_TESTING=OFF
"$CMAKE" --build "$WORK/build-libarchive" --parallel "$JOBS"
"$CMAKE" --install "$WORK/build-libarchive"

echo "Building static game-music-emu $GME_VERSION ($ARCH)..."
rm -rf "$WORK/build-gme"
"$CMAKE" -S "$GME_SRC" -B "$WORK/build-gme" "${COMMON_CMAKE[@]}" \
    -DBUILD_SHARED_LIBS=OFF -DGME_BUILD_SHARED=OFF -DGME_BUILD_STATIC=ON \
    -DGME_ZLIB=ON -DGME_BUILD_TESTING=OFF -DGME_BUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF
"$CMAKE" --build "$WORK/build-gme" --parallel "$JOBS"
"$CMAKE" --install "$WORK/build-gme"

# CMake uses CMAKE_OSX_ARCHITECTURES above. Autoconf needs both a target
# compiler and distinct build/host triples to avoid running ARM probes on Intel.
configure_args=(--prefix="$PREFIX" --libdir="$PREFIX/lib")
if [ "$ARCH" != "$(uname -m)" ]; then
    export CC="clang -arch $ARCH" CXX="clang++ -arch $ARCH"
    configure_args+=(--build="$(uname -m)-apple-darwin" --host="${ARCH/arm64/aarch64}-apple-darwin")
fi

echo "Building static libopenmpt $OPENMPT_VERSION ($ARCH)..."
(
    cd "$OPENMPT_SRC"
    ./configure "${configure_args[@]}" \
        --disable-shared --enable-static --disable-dependency-tracking \
        --disable-openmpt123 --disable-examples --disable-tests \
        --without-zlib --without-mpg123 --without-ogg --without-vorbis \
        --without-vorbisfile --without-flac --without-sndfile \
        --without-portaudio --without-portaudiocpp
    make -j"$JOBS"
    make install
)

echo "Building shared libsidplayfp $SIDPLAYFP_VERSION ($ARCH)..."
(
    cd "$SIDPLAYFP_SRC"
    ./configure "${configure_args[@]}" \
        --enable-shared --disable-static --disable-dependency-tracking \
        --without-gcrypt --without-exsid --without-usbsid
    make -j"$JOBS"
    make install
)

for lib in libarchive.a libopenmpt.a libgme.a; do
    if [ ! -f "$PREFIX/lib/$lib" ]; then
        echo "Missing expected static library: $PREFIX/lib/$lib" >&2
        exit 1
    fi
done
if ! ls "$PREFIX/lib"/libsidplayfp*.dylib >/dev/null 2>&1; then
    echo "Missing expected shared library: $PREFIX/lib/libsidplayfp*.dylib" >&2
    exit 1
fi
echo "macOS dependencies installed in $PREFIX"
