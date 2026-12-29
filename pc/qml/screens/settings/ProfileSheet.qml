import QtQuick
import Kumori

// Gives the stream settings in use a name, to have them again later.
FocusScope {
    id: panel
    signal closed()
    readonly property string name: field.text.trim()
    readonly property bool taken: App.settings.streamProfiles.includes(name)
    property string settled // what its button said when it was pressed: once saved, the name is taken
    Component.onCompleted: { Nav.push(panel); swell.open = true; if (!letters.first()) field.forceActiveFocus(Qt.OtherFocusReason); }
    Component.onDestruction: Nav.pop(panel)
    function leave() { swell.open = false; }
    function save() {
        if (!name || !swell.open) return;
        settled = yes.text;
        App.settings.saveProfile(name);
        leave();
    }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; waits: true; onGone: panel.closed() }
    Behind { id: own; page: Nav.page }
    Shield { onOutside: panel.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: (own.clear ? 0.42 : 0.6) * swell.shown }
    Item {
        anchors.centerIn: parent
        width: 860
        height: column.height + 112
        scale: swell.grow
        // Glass first and last, words only while it is whole, or they would lie over the page's own.
        Sheet { anchors.fill: parent; behind: own; opacity: App.reduced ? swell.shown : Math.min(1, 3 * swell.shown) }
        Column {
            id: column
            opacity: App.reduced ? swell.shown : Math.max(0, 1.4 * swell.shown - 0.4)
            x: 56
            y: 56
            width: parent.width - 112
            Words { text: "Save as Profile"; size: Theme.heading; weight: Font.Bold; Accessible.role: Accessible.Heading }
            Item { width: 1; height: 28 }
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
                    maximumLength: 32
                    Accessible.name: "Profile name"
                    Keys.onReturnPressed: panel.save()
                    Keys.onEnterPressed: panel.save()
                    Words { visible: !field.text && !field.preeditText; text: "Name"; size: 31; color: Theme.secondary; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Item { width: 1; height: 28 }
            Letters { id: letters; width: parent.width; tall: 58; into: field }
            Item { width: 1; height: 28; visible: letters.visible }
            Row {
                spacing: 18
                anchors.right: parent.right
                Action { under: own.clear; over: own.frost; text: "Cancel"; minimum: 200; onClicked: panel.leave() }
                Action { id: yes; under: own.clear; over: own.frost; text: panel.settled || (panel.taken ? "Replace" : "Save"); minimum: 200; enabled: panel.name !== "" || activeFocus; onClicked: panel.save() }
            }
        }
    }
}
