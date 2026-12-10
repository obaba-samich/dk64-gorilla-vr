#!/usr/bin/env bash
# The dk64vr: link handler (tools/install-play.sh registers it): the dashboard's Start DK64
# button opens dk64vr:start, which starts the game the way the headset's lobby does. Only these
# exact links do anything; anything else is logged and ignored.
set -uo pipefail
repo="$(cd -- "$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")/../.." && pwd)"
mkdir -p "$repo/run/logs"
log="$repo/run/logs/headset-start.log"
case "${1:-}" in
    dk64vr:start | dk64vr:start/ | dk64vr://start | dk64vr://start/)
        echo "[url-handler] $(date '+%F %T') Start DK64 from the PC dashboard" >>"$log"
        exec "$repo/tools/headset-start.sh" ;;
    dk64vr:test | dk64vr://test | dk64vr://test/)
        echo "[url-handler] $(date '+%F %T') test link received" >>"$log" ;;
    *)
        echo "[url-handler] $(date '+%F %T') ignored a link" >>"$log" ;;
esac
