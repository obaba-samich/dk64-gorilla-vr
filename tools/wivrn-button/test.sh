#!/usr/bin/env bash
# Headless test of the dashboard's Start DK64 button: WiVRn's real dashboard on a virtual X
# display (nothing on your screen), WiVRn's server started as usual, with the button pressed by
# itself after 2 s on the test link
# (url-handler.sh only logs it). Needs tools/install-play.sh run once (the link handler) and
# WiVRn not running. With ffmpeg, also saves the virtual display (only the dashboard is on it)
# as run/logs/wivrn-button.png.
set -uo pipefail
here="$(cd -- "$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")" && pwd)"
log="$here/../../run/logs/headset-start.log"
app=io.github.wivrn.wivrn
if pgrep -x wivrn-server >/dev/null || pgrep -x wivrn-dashboard >/dev/null; then
    echo "WiVRn is running; close it first" >&2; exit 2
fi
env_args=()
while IFS= read -r line; do env_args+=(--env="$line"); done < <("$here/make-override.sh" --test) || true
(( ${#env_args[@]} )) || { echo "FAIL: make-override.sh" >&2; exit 1; }
before=$(cat "$log" 2>/dev/null | wc -l)
shot="$here/../../run/logs/wivrn-button.png"
rm -f "$shot"
export DK64VR_SHOT="$shot"
out=$(env -u WAYLAND_DISPLAY timeout 20 xvfb-run -a -s '-screen 0 900x800x24' bash -c '
    flatpak run --socket=x11 --nosocket=wayland "$@" --env=QT_QPA_PLATFORM=xcb \
        --command=wivrn-dashboard io.github.wivrn.wivrn 2>&1 &
    sleep 1.8
    command -v ffmpeg >/dev/null && nice ffmpeg -loglevel error -f x11grab -video_size 900x800 \
        -i "$DISPLAY" -frames:v 1 -y "$DK64VR_SHOT" </dev/null
    sleep 3' _ "${env_args[@]}" 2>&1)
flatpak kill "$app" 2>/dev/null
"$here/make-override.sh" >/dev/null   # back to the copy without the self-press
grep -a '\[dk64vr\]' <<<"$out"
sleep 1
new=$(tail -n +$((before + 1)) "$log" 2>/dev/null)
ok=1
grep -q 'button: "Start DK64", visible true' <<<"$out" || { echo "FAIL: no button"; ok=0; }
grep -q 'test link received' <<<"$new" || { echo "FAIL: the link didn't reach url-handler.sh"; ok=0; }
(( ok )) && echo "PASS: the button is there and its link starts url-handler.sh"
[[ -f "$shot" ]] && echo "picture: $shot"
(( ok ))
