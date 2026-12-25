import QtQuick
import QtQuick.Effects
import Kumori

// Asks before something that can't be taken back. Focus starts on Cancel, so a reflex does no harm.
FocusScope {
    id: dialog
    property string icon
    property string question
    property string about
    property string yes
    signal agreed()
    signal closed()
    property bool done: false

    Component.onCompleted: { Nav.push(dialog); swell.open = true; cancel.forceActiveFocus(); }
    Component.onDestruction: Nav.pop(dialog)
    function leave() { swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; onGone: dialog.closed() }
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
            Icon { name: dialog.icon; size: 88; color: Theme.danger; anchors.horizontalCenter: parent.horizontalCenter }
            Item { width: 1; height: 30 }
            Words { width: parent.width; text: dialog.question; size: Theme.heading; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; maximumLineCount: 3 }
            Item { width: 1; height: 12 }
            Words { width: parent.width; text: dialog.about; color: Theme.secondary; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap }
            Item { width: 1; height: 44 }
            Row {
                spacing: 20
                anchors.horizontalCenter: parent.horizontalCenter
                Action { id: cancel; text: "Cancel"; minimum: 264; height: 80; onClicked: dialog.leave() }
                Action { text: dialog.yes; danger: true; minimum: 264; height: 80; onClicked: { if (dialog.done) return; dialog.done = true; dialog.leave(); dialog.agreed(); /* which may take the dialog with it */ } }
            }
        }
    }
}
