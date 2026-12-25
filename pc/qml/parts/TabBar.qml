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

    readonly property bool pointed: hover.hovered
    // At a desk it is the size of a window's own controls.
    readonly property real inset: Theme.couch ? 10 : 7
    readonly property real tabHeight: Theme.couch ? 64 : 50
    readonly property real tabRadius: Theme.couch ? 18 : 15
    width: row.width + inset * 2
    height: tabHeight + inset * 2
    y: (Theme.couch ? 32 : 28) - (height + 60) * (1 - slide.value)
    Spring { id: slide; to: bar.shown ? 1 : 0; response: App.reduced ? 0.09 : 0.42; damping: 1 }
    visible: slide.value > 0.01

    // What lies under the bar is not pointed at through it.
    HoverHandler { id: hover; blocking: true }
    RectangularShadow { anchors.fill: parent; radius: bar.tabRadius + bar.inset; blur: 36; offset.y: 8; color: "#40000000" }
    Glass { anchors.fill: parent; radius: bar.tabRadius + bar.inset; tint: 0.82 }

    // The selected tab's fill glides from one to the next.
    Rectangle {
        id: fill
        readonly property Item tab: tabs.count > bar.current ? tabs.itemAt(bar.current) : null
        Spring { id: at; onToChanged: if (value === 0) snap(to); response: App.reduced ? 0.09 : 0.36; damping: 0.9; near: 0.05; to: fill.tab ? fill.tab.x : 0 }
        Spring { id: wide; onToChanged: if (value === 0) snap(to); response: App.reduced ? 0.09 : 0.36; damping: 0.9; near: 0.05; to: fill.tab ? fill.tab.width : 0 }
        x: row.x + at.value
        width: wide.value
        y: bar.inset
        height: bar.tabHeight
        radius: bar.tabRadius
        color: "#2effffff"
    }
    Row {
        id: row
        x: bar.inset
        y: bar.inset
        Repeater {
            id: tabs
            model: bar.names
            Press {
                id: tab
                required property int index
                required property string modelData
                label: modelData
                landing: index === bar.current
                width: words.implicitWidth + (Theme.couch ? 60 : 44)
                height: bar.tabHeight
                followsPointer: false
                // The arrows choose as they go, as a tab bar does; the pointer has to press.
                onActiveFocusChanged: if (activeFocus && !App.mouse) bar.chosen(index)
                onClicked: bar.chosen(index)
                Accessible.role: Accessible.PageTab
                Accessible.selected: index === bar.current
                scale: App.reduced ? 1 : 1 + 0.04 * lift.value
                Spring { id: lift; to: tab.lit && !App.mouse ? 1 : 0; response: 0.44; damping: 0.84 }
                Rectangle { anchors.fill: parent; radius: bar.tabRadius; color: "#1fffffff"; opacity: tab.hovered && App.mouse && tab.index !== bar.current ? 1 : 0; Behavior on opacity { NumberAnimation { duration: 110 } } }
                Platter { id: platter; on: tab.lit && !App.mouse; radius: bar.tabRadius }
                Words {
                    id: words
                    anchors.centerIn: parent
                    text: tab.modelData
                    size: Theme.couch ? Theme.body : 26
                    weight: Font.DemiBold
                    color: platter.amount > 0.01 ? Theme.mix(Theme.primary, Theme.ink, platter.amount) : tab.index === bar.current || tab.hovered ? Theme.primary : Theme.secondary
                }
            }
        }
    }
}
