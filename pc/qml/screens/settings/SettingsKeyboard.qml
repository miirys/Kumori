import QtQuick
import Kumori

PanePage {
    id: page
    title: "Mouse and Keyboard"
    property string clash
    Component.onDestruction: App.shortcuts.stop()
    Connections {
        target: App.shortcuts
        function onTaken(name) { page.clash = name; }
        function onCatchingChanged() { page.clash = ""; }
    }
    Group {
        title: "Shortcuts While Playing"
        order: 1
        Repeater {
            model: App.shortcuts.list.length
            Entry {
                required property int index
                readonly property var modelData: App.shortcuts.list[index]
                readonly property bool waiting: App.shortcuts.catching === modelData.id
                title: modelData.name
                value: !waiting ? modelData.keys : page.clash ? "Used by " + page.clash : "Press the new keys"
                order: index + 1
                onClicked: App.shortcuts.change(modelData.id)
            }
        }
        Entry { visible: !App.shortcuts.standard; title: "Use Standard Shortcuts"; onClicked: { App.shortcuts.reset(); page.scrollTo(0); App.enter(page); } }
    }
    Group {
        title: "Keyboard"
        order: 7
        Entry { title: "Send System Keys to the Game"; detail: Qt.platform.os === "windows" ? "Alt+Tab, Windows Key" : "Alt+Tab, Super"; value: App.settings.keyboardGrab ? "On" : "Off"; order: 8; onClicked: App.settings.keyboardGrab = !App.settings.keyboardGrab }
    }
}
