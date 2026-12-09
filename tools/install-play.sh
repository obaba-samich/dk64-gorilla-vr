#!/usr/bin/env bash
# Puts a `dk64vr` command in ~/.local/bin that runs tools/play.sh from any folder, and a
# "Start DK64" app in WiVRn's headset lobby (a desktop entry WiVRn lists: Categories X-WiVRn-VR)
# that starts the game in VR from the headset.
set -euo pipefail
repo="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "$HOME/.local/bin"
ln -sfn "$repo/tools/play.sh" "$HOME/.local/bin/dk64vr"
echo "installed: $HOME/.local/bin/dk64vr -> $repo/tools/play.sh"

apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$apps"
icon="$repo/icons/app.png"
[[ -f "$icon" ]] || icon=applications-games
cat > "$apps/dk64-gorilla-vr.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Start DK64
Comment=DK64 Gorilla VR, started from the headset through WiVRn
Exec=$repo/tools/headset-start.sh
Icon=$icon
Terminal=false
Categories=Game;X-WiVRn-VR;
DESKTOP
echo "installed: $apps/dk64-gorilla-vr.desktop (\"Start DK64\" in WiVRn's headset lobby)"

case ":$PATH:" in
    *":$HOME/.local/bin:"*) echo "run it with: dk64vr" ;;
    *) echo "add ~/.local/bin to your PATH, or run $HOME/.local/bin/dk64vr" ;;
esac
