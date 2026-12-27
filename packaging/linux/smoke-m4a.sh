#!/usr/bin/env bash
# Run in an isolated D-Bus session and display, with a working audio sink.
set -euo pipefail

program="$(realpath "${1:?Pass the packaged HippoPlayer executable}")"
work="$(mktemp -d "${TMPDIR:-$PWD/build}/hippo-m4a.XXXXXXXX")"
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    rm -rf "$work"
}
trap cleanup EXIT

export HOME="$work" TMPDIR="$work"
export XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
export XDG_RUNTIME_DIR="$work/runtime"
mkdir -p -m 700 "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME/HippoPlayer"
printf '[General]\nvolume=0\nrestore=false\n' > "$XDG_CONFIG_HOME/HippoPlayer/HippoPlayer.conf"

# A positive edit-list start and a first packet with no PTS reproduce the
# premature EOF in Qt 6.8.3. Use generated silence and cover art.
ffmpeg -v error -f lavfi -i 'color=c=blue:s=64x64' -frames:v 1 -threads 1 "$work/cover.jpg"
ffmpeg -v error -f lavfi -i 'anullsrc=r=44100:cl=stereo' -i "$work/cover.jpg" \
    -map 0:a -map 1:v -c:a aac -c:v copy -disposition:v attached_pic \
    -t 8 -output_ts_offset 0.08 "$work/cover.m4a"
ffprobe -v error -select_streams v:0 -show_entries stream=start_pts -of csv=p=0 \
    "$work/cover.m4a" | grep -Eq '^[1-9][0-9]*$'
ffprobe -v error -read_intervals '%+#1' -show_entries packet=stream_index,pts -of csv=p=0 \
    "$work/cover.m4a" | grep -Fxq '1,N/A'

# The caller's PULSE_SERVER points outside this private instance directory.
QT_MEDIA_BACKEND=ffmpeg QT_LOGGING_RULES='qt.multimedia.ffmpeg*=true' \
    "$program" "$work/cover.m4a" > "$work/playback.log" 2>&1 &
pid=$!
for ((attempt=0; attempt<60; ++attempt)); do
    kill -0 "$pid" 2>/dev/null || break
    position="$(
        gdbus call --session --timeout 1 --dest org.mpris.MediaPlayer2.hippoplayer \
            --object-path /org/mpris/MediaPlayer2 \
            --method org.freedesktop.DBus.Properties.Get org.mpris.MediaPlayer2.Player Position \
            2>/dev/null | sed -nE 's/.*<int64 ([0-9]+)>.*/\1/p' || true
    )"
    if [ "${position:-0}" -ge 500000 ]; then
        echo "M4A with cover art and an edit list is playing (position: $position µs)"
        exit 0
    fi
    sleep 0.25
done
cat "$work/playback.log"
echo "M4A playback did not advance" >&2
exit 1
