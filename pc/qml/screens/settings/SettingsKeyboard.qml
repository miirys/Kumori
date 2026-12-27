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
        Repeater {
            model: App.shortcuts.list.length
            Entry {
                required property int index
                readonly property var modelData: App.shortcuts.list[index]
                readonly property bool waiting: App.shortcuts.catching === modelData.id
                title: modelData.name
                value: !waiting ? modelData.keys : page.clash ? "Used by " + page.clash : "Press the new keys"
                onActiveFocusChanged: if (!activeFocus && waiting) App.shortcuts.stop()
                onClicked: App.shortcuts.change(modelData.id)
            }
        }
        Entry { visible: !App.shortcuts.standard; title: "Use Standard Shortcuts"; onClicked: { App.shortcuts.reset(); page.scrollTo(0); App.enter(page); } }
    }
    Group {
        title: "Keyboard"
        Entry { title: "Send System Keys"; detail: Qt.platform.os === "windows" ? "Alt+Tab, Windows Key" : "Alt+Tab, Super"; toggles: true; on: App.settings.keyboardGrab; onClicked: App.settings.keyboardGrab = !App.settings.keyboardGrab }
    }
}
