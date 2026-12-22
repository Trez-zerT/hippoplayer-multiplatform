#!/usr/bin/env bash
# Exercise deployed binaries; never modify the uploaded packages.
set -euo pipefail
build="$PWD/build"
mkdir -p "$build/graphics"
cd "$build/graphics"
unset QT_PLUGIN_PATH QML2_IMPORT_PATH LD_LIBRARY_PATH DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH
export HIPPO_PROJECTM_DEBUG=1

check() {
    local status=0
    "$@" || status=$?
    if [ -f projectm.log ]; then cat projectm.log; fi
    if [ -f result.txt ]; then
        cat result.txt
        cat result.txt >> "$GITHUB_STEP_SUMMARY"
    fi
    if [ "$status" = 77 ] && grep -q '^UNTESTED:' result.txt; then
        echo "::warning::$(cat result.txt)"
        return 0
    fi
    if [ "$status" != 0 ] || ! grep -q '^PASS:' result.txt; then
        echo "::error::projectM smoke test failed (exit $status)"
        exit 1
    fi
}

case "$RUNNER_OS" in
    Linux)
        export LIBGL_ALWAYS_SOFTWARE=1 QT_QPA_PLATFORM=xcb
        check xvfb-run -a -s '-screen 0 960x540x24 +extension GLX' \
            "$build"/appimage/HippoPlayer-*.AppImage --appimage-extract-and-run --projectm-smoke
        ;;
    macOS)
        check "$build/HippoPlayer.app/Contents/MacOS/HippoPlayer" --projectm-smoke
        ;;
    Windows)
        app="$build/dist/HippoPlayer/app"
        check "$app/HippoPlayer.exe" --projectm-smoke --matrix
        if grep -q '^UNTESTED:' result.txt; then
            # Hosted Windows often provides only OpenGL 1.1. Retry with
            # app-local Mesa after packaging, preserving the native result.
            mkdir native
            mv result.txt native/
            if [ -f projectm.log ]; then mv projectm.log native/; fi
            curl -fsSL --retry 3 -o "$build/mesa.7z" \
                https://github.com/pal1000/mesa-dist-win/releases/download/26.3.2/mesa3d-26.3.2-release-msvc.7z
            echo "c84f03ab5732298821e9d72c9d459f5301a1f1a98ce9a195f0e5fabfc8056d08  $build/mesa.7z" | sha256sum -c -
            '/c/Program Files/7-Zip/7z.exe' e "$(cygpath -w "$build/mesa.7z")" \
                "-o$(cygpath -w "$app")" 'x64/opengl32.dll' 'x64/libgallium_wgl.dll' -y
            export GALLIUM_DRIVER=llvmpipe
            echo "Windows Mesa software rendering retry:" >> "$GITHUB_STEP_SUMMARY"
            check "$app/HippoPlayer.exe" --projectm-smoke --matrix
        fi
        ;;
    *) exit 1 ;;
esac
