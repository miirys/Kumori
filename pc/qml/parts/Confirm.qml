import QtQuick
import QtQuick.Effects
import Kumori

// Asks before something that can't be taken back. Focus starts on Cancel, so a reflex does no harm.
FocusScope {
    id: dialog
    property string question
    property string about
    property string yes
    property var behind: own    // what its glass looks through
    signal agreed()
    signal closed()
    property bool done: false

    Component.onCompleted: { Nav.push(dialog); swell.open = true; cancel.forceActiveFocus(); }
    Component.onDestruction: Nav.pop(dialog)
    // Decided, one way or the other. What is pressed while it leaves no longer counts.
    function leave() { done = true; swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; waits: true; onGone: dialog.closed() }
    Behind { id: own; page: dialog.behind === own ? Nav.page : null }
    Shield { onOutside: dialog.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: (dialog.behind.clear ? 0.42 : 0.6) * swell.shown }
    Item {
        anchors.centerIn: parent
        width: 860
        height: words.height + 108
        opacity: swell.shown
        scale: swell.grow
        Sheet { anchors.fill: parent; behind: dialog.behind }
        Column {
            id: words
            anchors.centerIn: parent
            width: parent.width - 128
            Words { width: parent.width; text: dialog.question; size: Theme.heading; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; maximumLineCount: 3 }
            Item { width: 1; height: 12 }
            Words { width: parent.width; text: dialog.about; color: Theme.secondary; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap }
            Item { width: 1; height: 44 }
            Row {
                spacing: 20
                anchors.horizontalCenter: parent.horizontalCenter
                Action { id: cancel; under: dialog.behind.clear; over: dialog.behind.frost; text: "Cancel"; minimum: 264; height: 80; onClicked: dialog.leave() }
                Action { under: dialog.behind.clear; over: dialog.behind.frost; text: dialog.yes; danger: true; minimum: 264; height: 80; onClicked: { if (dialog.done) return; dialog.leave(); dialog.agreed(); /* which may take the dialog with it */ } }
            }
        }
    }
}
