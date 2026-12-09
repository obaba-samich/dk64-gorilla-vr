#!/usr/bin/env bash
# Started by WiVRn from the headset (the "Start DK64" app in its lobby, installed by
# tools/install-play.sh): the game in VR on WiVRn's runtime, no build, no terminal.
# Output goes to run/logs/last-run.log as with tools/run.sh, and this script's own lines to
# run/logs/headset-start.log.
set -uo pipefail
repo="$(cd -- "$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")/.." && pwd)"
mkdir -p "$repo/run/logs"
exec >>"$repo/run/logs/headset-start.log" 2>&1
echo "[headset-start] $(date '+%F %T') starting from the headset"

if pgrep -x DK64Recompiled >/dev/null; then
    echo "[headset-start] the game is already running"
    exit 0
fi

# WiVRn's runtime, as tools/play.sh does (the game doesn't depend on the active-runtime file)
json="$(flatpak info --show-location io.github.wivrn.wivrn 2>/dev/null)/files/share/openxr/1/openxr_wivrn.json"
if [[ -f "$json" ]]; then
    export XR_RUNTIME_JSON="$json"
fi

exec "$repo/tools/run.sh" --vr
