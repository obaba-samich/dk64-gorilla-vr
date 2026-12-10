// The "Start DK64" button in WiVRn's dashboard, bottom right of its main page.
//
// WiVRn's dashboard (a flatpak) keeps its own QML in its binary, ahead of any import path, so
// it can't be edited from outside. What it does take from outside is the Qt Quick Controls
// style: it only picks KDE's (org.kde.desktop) when QT_QUICK_CONTROLS_STYLE is unset.
// tools/play.sh sets it to this style, which is KDE's for everything (qmldir: import
// org.kde.desktop auto) except the window type, this file: the same window plus the button.
// KIRIGAMI_FORCE_STYLE keeps Kirigami's KDE theme.
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls as Controls
import org.kde.kirigami as Kirigami
import io.github.wivrn.wivrn

T.ApplicationWindow {
    id: dk64win
    color: dk64win.palette.window

    // only WiVRn's main window (a Kirigami window with its page stack)
    readonly property bool dk64Main: typeof dk64win.pageStack !== "undefined" && dk64win.pageStack !== null
    // true only in the copy test.sh makes (make-override.sh --test); not an argument: the
    // dashboard passes its arguments on to WiVRn's server, which refuses unknown ones
    readonly property bool dk64Testing: false
    property bool dk64Starting: false

    function dk64Start(url) {
        console.warn("[dk64vr] opening " + url);
        dk64Starting = true;
        dk64StartingTimer.restart();
        Qt.openUrlExternally(url);
    }

    Timer {
        id: dk64StartingTimer
        interval: 15000
        onTriggered: dk64win.dk64Starting = false
    }

    Controls.Button {
        id: dk64StartButton
        z: 1000
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Kirigami.Units.largeSpacing
        visible: dk64win.dk64Main && dk64win.pageStack.depth === 1
        icon.name: "media-playback-start"
        text: WivrnServer.sessionRunning ? qsTr("DK64 running")
            : dk64win.dk64Starting ? qsTr("Starting DK64...")
            : qsTr("Start DK64")
        enabled: WivrnServer.headsetConnected && !WivrnServer.sessionRunning && !dk64win.dk64Starting
        Controls.ToolTip.visible: hovered && !WivrnServer.headsetConnected
        Controls.ToolTip.text: qsTr("Connect the headset first")
        onClicked: dk64win.dk64Start("dk64vr:start")
    }

    // Headless test (tools/wivrn-button/test.sh): the same path with the handler's test link,
    // which only writes a log line.
    Timer {
        running: dk64win.dk64Testing && dk64win.dk64Main
        interval: 2000
        onTriggered: {
            console.warn("[dk64vr] button: \"" + dk64StartButton.text + "\", visible " + dk64StartButton.visible
                + ", at " + Math.round(dk64StartButton.x) + "," + Math.round(dk64StartButton.y)
                + " size " + Math.round(dk64StartButton.width) + "x" + Math.round(dk64StartButton.height)
                + " in a " + dk64win.width + "x" + dk64win.height + " window, style " + Kirigami.Theme.textColor);
            dk64win.dk64Start("dk64vr:test");
        }
    }
}
