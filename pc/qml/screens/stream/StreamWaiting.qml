import QtQuick
import Kumori

// From Play to the first picture: the game, one line that says what is happening now, and Cancel.
FocusScope {
    id: page
    readonly property bool queued: App.player.phase === Player.Queued
    Component.onCompleted: { Nav.push(page); cancel.forceActiveFocus(Qt.OtherFocusReason); }
    Component.onDestruction: Nav.pop(page)
    Keys.onEscapePressed: App.player.cancel()
    Keys.onBackPressed: App.player.cancel()

    StreamBackdrop { anchors.fill: parent; }
    Column {
        x: Theme.safeX
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.safeY
        width: 1000
        spacing: Theme.group
        Words { width: parent.width; text: App.player.game.valid ? App.player.game.title : "Starting your game"; size: Theme.title; weight: Font.Bold; wrapMode: Text.WordWrap; maximumLineCount: 2; Accessible.role: Accessible.Heading }
        Swap { visible: page.queued; size: Theme.shelf; weight: Font.DemiBold; text: page.queued ? App.player.queue === 1 ? "You're next in the queue" : "Number " + App.player.queue.toLocaleString(Qt.locale(), "f", 0) + " in the queue" : "" }
        Row {
            spacing: 20
            Spinner { size: 40 }
            Swap { anchors.verticalCenter: parent.verticalCenter; color: Theme.secondary; text: page.queued ? "Waiting for a free rig" : App.player.message }
        }
        Item { width: 1; height: 1 }
        Action { id: cancel; text: "Cancel"; icon: "x"; onClicked: App.player.cancel() }
    }
}
