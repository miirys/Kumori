import QtQuick
import QtQuick.Effects
import Kumori

// The end of a session, or a stream that stopped: which, why, and the useful next step first.
FocusScope {
    id: page
    // As they were when it ended: closing the page clears them while it still fades.
    property bool failed: false
    property string message
    property bool safe: false
    property bool held: false
    property int steps: 0
    Component.onCompleted: {
        failed = App.player.failed;
        message = App.player.message;
        safe = failed && App.player.offersSafeMode;
        held = failed && App.player.holdsSession;
        Nav.push(page);
        swell.open = true;
        (failed ? again : close).forceActiveFocus(Qt.OtherFocusReason);
    }
    Component.onDestruction: Nav.pop(page)
    // The panel goes first, so its words never lie over the page's own.
    Connections { target: App.player; function onPhaseChanged() { if (App.player.phase === Player.None) swell.open = false; } }
    Keys.onEscapePressed: App.player.dismiss()
    Keys.onBackPressed: App.player.dismiss()

    Swell { id: swell }
    StreamBackdrop { anchors.fill: parent; }
    Item {
        anchors.centerIn: parent
        width: 1000
        height: words.height + 108
        opacity: swell.shown
        scale: swell.grow
        RectangularShadow { anchors.fill: parent; radius: 48; blur: 120; offset.y: 30; color: "#80000000" }
        Glass { anchors.fill: parent; radius: 48; tint: 0.86 }
        Column {
            id: words
            y: 52
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 128
            Icon { name: page.failed ? "warning" : "power"; size: 88; anchors.horizontalCenter: parent.horizontalCenter }
            Item { width: 1; height: 28 }
            Words { width: parent.width; text: App.player.game.valid ? App.player.game.title : ""; visible: text !== ""; size: Theme.callout - 1; weight: Font.DemiBold; color: Theme.secondary; horizontalAlignment: Text.AlignHCenter; bottomPadding: 8 }
            Words { width: parent.width; text: page.failed ? "The stream stopped" : "Session ended"; size: Theme.title; weight: Font.Bold; horizontalAlignment: Text.AlignHCenter; Accessible.role: Accessible.Heading }
            Words { width: parent.width; topPadding: 14; text: page.message; color: Theme.secondary; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; lineHeight: 1.15 }
            Item { width: 1; height: 44 }
            Grid {
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property bool stacked: page.safe && page.held
                columns: stacked ? 1 : 4
                spacing: stacked ? 16 : 20
                Action { id: again; visible: page.failed; text: "Try Again"; icon: "arrow-clockwise"; minimum: parent.stacked ? 520 : 0; onClicked: App.player.retry() }
                Action { visible: page.safe; text: "Try 1080p at 60 fps"; minimum: parent.stacked ? 520 : 0; onClicked: App.player.retrySafe() }
                Action { visible: page.held; text: "End Game"; danger: true; minimum: parent.stacked ? 520 : 0; onClicked: App.player.quit() }
                Action { id: close; text: page.failed ? "Close" : "Done"; minimum: parent.stacked ? 520 : 200; onClicked: App.player.dismiss() }
            }
        }
    }
}
