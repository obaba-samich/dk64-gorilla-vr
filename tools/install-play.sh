#!/usr/bin/env bash
# Puts a `dk64vr` command in ~/.local/bin that runs tools/play.sh from any folder, and a
# "Start DK64" app in WiVRn's headset lobby (a desktop entry WiVRn lists: Categories X-WiVRn-VR)
# that starts the game in VR from the headset, and the dk64vr: link the Start DK64 button in
# WiVRn's PC dashboard opens (tools/wivrn-button: the button, only when started by dk64vr).
set -euo pipefail
repo="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "$HOME/.local/bin"
ln -sfn "$repo/tools/play.sh" "$HOME/.local/bin/dk64vr"
echo "installed: $HOME/.local/bin/dk64vr -> $repo/tools/play.sh"

# The desktop menu's folder, plus the WiVRn flatpak's own data folder: inside the flatpak
# XDG_DATA_HOME is ~/.var/app/io.github.wivrn.wivrn/data, so that's the only user folder its
# server scans for X-WiVRn-VR apps (it starts them on the host with flatpak-spawn).
dirs=("${XDG_DATA_HOME:-$HOME/.local/share}/applications")
if flatpak info io.github.wivrn.wivrn >/dev/null 2>&1; then
    dirs+=("$HOME/.var/app/io.github.wivrn.wivrn/data/applications")
fi
icon="$repo/icons/app.png"
[[ -f "$icon" ]] || icon=applications-games
for apps in "${dirs[@]}"; do
    mkdir -p "$apps"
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
done

# The dk64vr: link (the dashboard button): the dashboard is sandboxed, so it asks the desktop to
# open the link, and the desktop runs this handler on the host. It only acts on dk64vr:start.
apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
cat > "$apps/dk64-gorilla-vr-link.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=DK64 Gorilla VR link
Comment=Starts DK64 Gorilla VR from WiVRn's PC dashboard (its Start DK64 button)
Exec=$repo/tools/wivrn-button/url-handler.sh %u
Icon=$icon
Terminal=false
NoDisplay=true
MimeType=x-scheme-handler/dk64vr;
DESKTOP
command -v update-desktop-database >/dev/null && update-desktop-database -q "$apps" || true
command -v xdg-mime >/dev/null && xdg-mime default dk64-gorilla-vr-link.desktop x-scheme-handler/dk64vr || true
echo "installed: $apps/dk64-gorilla-vr-link.desktop (the dashboard's Start DK64 button opens it)"

case ":$PATH:" in
    *":$HOME/.local/bin:"*) echo "run it with: dk64vr" ;;
    *) echo "add ~/.local/bin to your PATH, or run $HOME/.local/bin/dk64vr" ;;
esac
