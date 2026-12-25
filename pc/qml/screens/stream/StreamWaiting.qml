import QtQuick
import Kumori

// From Play to the first picture: the game, one line that says what is happening now, and Cancel.
FocusScope {
    id: page
    // As they last were, once it is over.
    property bool queued: false
    property int queue: 0
    property string message
    function read() {
        if (App.player.phase === Player.None) return;
        queued = App.player.phase === Player.Queued;
        queue = App.player.queue;
        message = App.player.message;
    }
    Connections { target: App.player; function onPhaseChanged() { page.read(); } }
    Component.onCompleted: { read(); Nav.push(page); cancel.forceActiveFocus(Qt.OtherFocusReason); }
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
        // The words go first, so they never lie over the page's own.
        opacity: App.player.phase === Player.None ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: App.reduced ? 90 : 150; easing.type: Easing.OutQuad } }
        Words { width: parent.width; text: App.player.game.valid ? App.player.game.title : "Starting your game"; size: Theme.title; weight: Font.Bold; wrapMode: Text.WordWrap; maximumLineCount: 2; Accessible.role: Accessible.Heading }
        Swap { visible: page.queued; size: Theme.shelf; weight: Font.DemiBold; text: page.queued ? page.queue === 1 ? "You're next in the queue" : "Number " + page.queue.toLocaleString(Qt.locale(), "f", 0) + " in the queue" : "" }
        Row {
            spacing: 20
            Spinner { size: 40 }
            Swap { anchors.verticalCenter: parent.verticalCenter; color: Theme.secondary; text: page.queued ? "Waiting for a free rig" : page.message }
        }
        Item { width: 1; height: 1 }
        Action { id: cancel; text: "Cancel"; icon: "x"; onClicked: App.player.cancel() }
    }
}
