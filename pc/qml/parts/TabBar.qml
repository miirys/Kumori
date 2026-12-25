import QtQuick
import QtQuick.Effects
import Kumori

// Home, Library, Search and Settings.
Item {
    id: bar
    property int current: 0
    property var names: ["Home", "Library", "Search", "Settings"]
    property bool shown: true
    signal chosen(int index)

    width: row.width + 20
    height: 84
    y: 32 - (height + 60) * (1 - slide.value)
    Spring { id: slide; to: bar.shown ? 1 : 0; response: App.reduced ? 0.09 : 0.42; damping: 1 }
    visible: slide.value > 0.01

    RectangularShadow { anchors.fill: parent; radius: 26; blur: 40; offset.y: 8; color: "#59000000" }
    Glass { anchors.fill: parent; radius: 26; tint: 0.86 }

    // The selected tab's fill glides from one to the next.
    Rectangle {
        id: fill
        readonly property Item tab: tabs.count > bar.current ? tabs.itemAt(bar.current) : null
        Spring { id: at; onToChanged: if (value === 0) snap(to); response: App.reduced ? 0.09 : 0.36; damping: 0.9; near: 0.05; to: fill.tab ? fill.tab.x : 0 }
        Spring { id: wide; onToChanged: if (value === 0) snap(to); response: App.reduced ? 0.09 : 0.36; damping: 0.9; near: 0.05; to: fill.tab ? fill.tab.width : 0 }
        x: row.x + at.value
        width: wide.value
        y: 10
        height: 64
        radius: 18
        color: "#2effffff"
    }
    Row {
        id: row
        x: 10
        y: 10
        Repeater {
            id: tabs
            model: bar.names
            Press {
                id: tab
                required property int index
                required property string modelData
                label: modelData
                landing: index === bar.current
                width: words.implicitWidth + 60
                height: 64
                followsPointer: false
                // The arrows choose as they go, as a tab bar does; the pointer has to press.
                onActiveFocusChanged: if (activeFocus && !App.mouse) bar.chosen(index)
                onClicked: bar.chosen(index)
                Accessible.role: Accessible.PageTab
                Accessible.selected: index === bar.current
                scale: App.reduced ? 1 : 1 + 0.04 * lift.value
                Spring { id: lift; to: tab.lit && !App.mouse ? 1 : 0; response: 0.44; damping: 0.84 }
                Rectangle { anchors.fill: parent; radius: 18; color: "#1fffffff"; opacity: tab.hovered && App.mouse && tab.index !== bar.current ? 1 : 0; Behavior on opacity { NumberAnimation { duration: 110 } } }
                Platter { id: platter; on: tab.lit && !App.mouse; radius: 18 }
                Words {
                    id: words
                    anchors.centerIn: parent
                    text: tab.modelData
                    size: Theme.body
                    weight: Font.DemiBold
                    color: platter.amount > 0.01 ? Theme.mix(Theme.primary, Theme.ink, platter.amount) : tab.index === bar.current || tab.hovered ? Theme.primary : Theme.secondary
                }
            }
        }
    }
}
