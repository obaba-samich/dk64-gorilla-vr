#!/usr/bin/env bash
# Copies the Dk64vr Qt Quick Controls style (the dashboard's Start DK64 button) to where the
# WiVRn flatpak can read it, and prints the environment tools/play.sh starts WiVRn with: one
# NAME=value per line. Prints nothing (exit 1) if it can't, so the stock dashboard starts.
set -uo pipefail
here="$(cd -- "$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")" && pwd)"
app=io.github.wivrn.wivrn
flatpak info "$app" >/dev/null 2>&1 || exit 1
# inside the sandbox only the app's own folder under ~/.var is visible
root="$HOME/.var/app/$app/data/dk64vr-qml"
mkdir -p "$root/Dk64vr" || exit 1
cp "$here/Dk64vr/qmldir" "$root/Dk64vr/" || exit 1
if [[ "${1:-}" == "--test" ]]; then   # test.sh: the button presses itself on the test link
    sed 's/readonly property bool dk64Testing: false/readonly property bool dk64Testing: true/' \
        "$here/Dk64vr/ApplicationWindow.qml" >"$root/Dk64vr/ApplicationWindow.qml" || exit 1
else
    cp "$here/Dk64vr/ApplicationWindow.qml" "$root/Dk64vr/" || exit 1
fi
echo "QML_IMPORT_PATH=$root"
echo "QT_QUICK_CONTROLS_STYLE=Dk64vr"
echo "KIRIGAMI_FORCE_STYLE=org.kde.desktop"
