import QtQuick
import QtQuick.Effects
import Kumori

// Typing into the game from the menu: a sign-in, a chat line, a name. Send types it on the rig.
FocusScope {
    id: panel
    signal closed()
    property var behind // what its glass looks through
    property string sent
    Component.onCompleted: { Nav.push(panel); swell.open = true; start(); }
    function start() { if (!letters.first()) field.forceActiveFocus(Qt.OtherFocusReason); }
    Component.onDestruction: Nav.pop(panel)
    function leave() { swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()
    function send(enter) {
        const n = field.text.length;
        if (!n || !swell.open) return;
        App.typeText(field.text);
        if (enter) App.tapKey(0x0d);
        field.clear();
        sent = "Typed " + n + (n === 1 ? " character" : " characters") + (enter ? " and pressed Enter" : "");
        if (!App.pad) field.forceActiveFocus(Qt.OtherFocusReason);
    }

    Swell { id: swell; onGone: panel.closed() }
    Shield { onOutside: panel.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: 0.5 * swell.shown }
    Item {
        anchors.centerIn: parent
        width: 1040
        height: column.height + 112
        opacity: swell.shown
        scale: swell.grow
        Sheet { anchors.fill: parent; behind: panel.behind }
        Column {
            id: column
            x: 56
            y: 56
            width: parent.width - 112
            Row {
                spacing: 18
                Icon { name: "keyboard"; size: 42; anchors.verticalCenter: parent.verticalCenter }
                Words { text: "Type in the Game"; size: Theme.shelf; weight: Font.DemiBold }
            }
            Item {
                width: 1 // a column leaves out what has no width
                height: 48
                Words { y: 8; text: panel.sent; size: Theme.callout - 3; color: Theme.secondary }
            }
            Rectangle {
                width: parent.width
                height: 88
                radius: Theme.panelRadius
                color: field.activeFocus ? "#52000000" : "#33000000"
                TextInput {
                    id: field
                    anchors { left: parent.left; right: parent.right; margins: 28; verticalCenter: parent.verticalCenter }
                    activeFocusOnTab: true
                    font.family: "Kumori Text"
                    font.pixelSize: 31
                    color: Theme.primary
                    selectionColor: "#66ffffff"
                    selectedTextColor: Theme.primary
                    selectByMouse: true
                    clip: true
                    maximumLength: 1000
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: "Text to type"
                    Keys.onReturnPressed: panel.send(true)
                    Keys.onEnterPressed: panel.send(true)
                    Words { visible: !field.text && !field.preeditText; text: "Text to type"; size: 31; color: Theme.secondary; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Item { width: 1; height: 28 }
            Letters { id: letters; width: parent.width; tall: 58; into: field }
            Item { width: 1; height: 28; visible: letters.visible }
            Row {
                spacing: 18
                Action { under: panel.behind.clear; over: panel.behind.frost; text: "Send"; icon: "upload-simple"; enabled: field.text !== "" || activeFocus; onClicked: panel.send(false) }
                Action { under: panel.behind.clear; over: panel.behind.frost; text: "Send and Enter"; icon: "arrow-elbow-down-left"; enabled: field.text !== "" || activeFocus; onClicked: panel.send(true) }
            }
            Words { topPadding: 32; bottomPadding: 14; text: "Keys"; size: Theme.caption; weight: Font.DemiBold; color: Theme.secondary }
            Row {
                spacing: 14
                Repeater {
                    model: [["Enter", 0x0d], ["Backspace", 0x08], ["Tab", 0x09], ["Esc", 0x1b]]
                    Action { under: panel.behind.clear; over: panel.behind.frost; required property var modelData; height: 68; text: modelData[0]; onClicked: { if (!swell.open) return; App.tapKey(modelData[1]); panel.sent = "Pressed " + modelData[0]; } }
                }
            }
        }
    }
}
