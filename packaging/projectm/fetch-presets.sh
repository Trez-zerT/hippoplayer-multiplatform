#!/usr/bin/env bash
# Fetch the pinned projectM classic preset and MilkDrop texture packs into
# <dest>/presets for bundling with HippoPlayer.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
DEST="${1:-$ROOT/build/projectm-data}"
WORK="${2:-$ROOT/build/projectm-work}"

PRESETS_URL="https://github.com/projectM-visualizer/presets-projectm-classic/archive/14a6244a7d32eb7e114e1a92d1cb93358cdcc54a.tar.gz"
PRESETS_SHA="0c80809996327112f19dc8a94e56a2b38727b5841ff4614fd9d6568e8b8f22b0"
TEXTURES_URL="https://github.com/projectM-visualizer/presets-milkdrop-texture-pack/archive/6368812f27bc747b517218fbf89d21d59afce4d9.tar.gz"
TEXTURES_SHA="6e6ea0a0363334a79cf15e5c79115e1b99a24993c4238f14d222d9eea91c52b7"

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

mkdir -p "$DEST" "$WORK"
fetch "$PRESETS_URL" "$PRESETS_SHA" "presets-projectm-classic.tar.gz"
fetch "$TEXTURES_URL" "$TEXTURES_SHA" "presets-milkdrop-texture-pack.tar.gz"

PRESETS_ROOT="$WORK/presets-projectm-classic-14a6244a7d32eb7e114e1a92d1cb93358cdcc54a"
TEXTURES_ROOT="$WORK/presets-milkdrop-texture-pack-6368812f27bc747b517218fbf89d21d59afce4d9"
if [ ! -d "$PRESETS_ROOT" ]; then
    tar -xzf "$WORK/presets-projectm-classic.tar.gz" -C "$WORK"
fi
if [ ! -d "$TEXTURES_ROOT" ]; then
    tar -xzf "$WORK/presets-milkdrop-texture-pack.tar.gz" -C "$WORK"
fi

mkdir -p "$DEST/presets/textures"
cp -a "$PRESETS_ROOT/." "$DEST/presets/"
cp -a "$TEXTURES_ROOT/textures/." "$DEST/presets/textures/"
echo "projectM presets installed in $DEST/presets"
