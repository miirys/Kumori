import QtQuick
import Kumori

// Letters for a controller, under the field they go into. They are only there while one leads.
FocusScope {
    id: letters
    property var into            // a TextInput
    property bool plain: false   // for a title: no capitals and no signs
    property real tall: 66
    readonly property real gap: 8
    readonly property real wide: (width - 9 * gap) / 10
    property bool capitals: false
    property bool signs: false
    readonly property var rows: signs ? ["1234567890", "!@#$%^&*()", "-_=+[]{}\\|", ";:'\",.<>/?"]
        : ["1234567890", "qwertyuiop", "asdfghjkl'", plain ? "zxcvbnm-:&" : "zxcvbnm.-@"]

    readonly property bool on: App.pad
    visible: on
    height: visible ? all.height : 0
    onOnChanged: if (!on && activeFocus) into.forceActiveFocus(Qt.OtherFocusReason)
    function first() { return App.enter(all); }
    function put(c) {
        if (into.selectedText) into.remove(into.selectionStart, into.selectionEnd);
        into.insert(into.cursorPosition, c);
        capitals = false;
    }
    function erase() {
        if (into.selectedText) into.remove(into.selectionStart, into.selectionEnd);
        else if (into.cursorPosition > 0) into.remove(into.cursorPosition - 1, into.cursorPosition);
    }
    Keys.onMenuPressed: erase() // X
    // Someone may still type with a real one.
    Keys.onPressed: e => {
        if (e.key === Qt.Key_Backspace) erase();
        else if (e.text > " " && e.text !== "\u007f") put(e.text);
        else return;
        e.accepted = true;
    }

    component Letter: Press {
        id: letter
        property string says
        property string sign
        property bool held: false
        label: says
        followsPointer: false
        width: letters.wide
        height: letters.tall
        scale: App.reduced ? 1 : 1 - 0.06 * push.value
        Spring { id: push; to: letter.pressed ? 1 : 0; response: 0.18; damping: 1 }
        Rectangle {
            anchors.fill: parent
            radius: 16
            color: letter.lit ? Theme.primary : letter.held ? "#4dffffff" : "#1affffff"
            Behavior on color { ColorAnimation { duration: 90 } }
        }
        Words { visible: !letter.sign; anchors.centerIn: parent; text: letter.says; size: Math.min(Theme.body, letters.tall * 0.44); color: letter.lit ? Theme.ink : Theme.primary }
        Icon { visible: letter.sign !== ""; anchors.centerIn: parent; name: letter.sign; size: 30; color: letter.lit ? Theme.ink : Theme.primary }
    }

    Column {
        id: all
        width: parent.width
        spacing: letters.gap
        Repeater {
            model: 4
            Row {
                id: row
                required property int index
                spacing: letters.gap
                Repeater {
                    model: 10
                    Letter {
                        required property int index
                        readonly property string c: letters.rows[row.index][index]
                        says: letters.capitals ? c.toUpperCase() : c
                        landing: row.index === 1 && index === 0
                        onClicked: letters.put(says)
                    }
                }
            }
        }
        Row {
            spacing: letters.gap
            Letter { visible: !letters.plain; width: 2 * letters.wide + letters.gap; says: "Shift"; held: letters.capitals; onClicked: { letters.signs = false; letters.capitals = !letters.capitals; } }
            Letter { visible: !letters.plain; width: 2 * letters.wide + letters.gap; says: letters.signs ? "Letters" : "Signs"; onClicked: { letters.capitals = false; letters.signs = !letters.signs; } }
            Letter { width: (letters.plain ? 7 : 4) * (letters.wide + letters.gap) - letters.gap; says: "Space"; onClicked: letters.put(" ") }
            Letter { width: (letters.plain ? 3 : 2) * (letters.wide + letters.gap) - letters.gap; says: "Delete"; onClicked: letters.erase() }
        }
    }
}
