import QtQuick
import QtQuick.Effects
import Kumori

// Asks before a running game ends. Focus starts on Cancel, so a reflex does no harm.
FocusScope {
    id: dialog
    property string game
    signal ended()
    signal closed()
    property bool yes: false

    Component.onCompleted: { Nav.push(dialog); swell.open = true; cancel.forceActiveFocus(); }
    Component.onDestruction: Nav.pop(dialog)
    function leave() { swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; onGone: { dialog.closed(); } }
    Shield { onOutside: dialog.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: 0.6 * swell.shown }
    Item {
        anchors.centerIn: parent
        width: 860
        height: words.height + 108
        opacity: swell.shown
        scale: swell.grow
        RectangularShadow { anchors.fill: parent; radius: 40; blur: 120; offset.y: 30; color: "#80000000" }
        Glass { anchors.fill: parent; radius: 40; tint: 0.94 }
        Column {
            id: words
            anchors.centerIn: parent
            width: parent.width - 128
            Icon { name: "power"; size: 88; color: Theme.danger; anchors.horizontalCenter: parent.horizontalCenter }
            Item { width: 1; height: 30 }
            Words { width: parent.width; text: "End " + dialog.game + "?"; size: Theme.heading; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; maximumLineCount: 3 }
            Item { width: 1; height: 12 }
            Words { width: parent.width; text: "Unsaved progress will be lost."; color: Theme.secondary; horizontalAlignment: Text.AlignHCenter }
            Item { width: 1; height: 44 }
            Row {
                spacing: 20
                anchors.horizontalCenter: parent.horizontalCenter
                Action { id: cancel; text: "Cancel"; minimum: 264; height: 80; onClicked: dialog.leave() }
                Action { text: "End Game"; danger: true; minimum: 264; height: 80; onClicked: { if (dialog.yes) return; dialog.yes = true; dialog.ended(); dialog.leave(); } }
            }
        }
    }
}
