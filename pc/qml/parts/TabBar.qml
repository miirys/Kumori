import QtQuick
import QtQuick.Effects
import Kumori

// Home, Library, Search and Settings.
FocusScope {
    id: bar
    property int current: 0
    property var names: ["Home", "Library", "Search", "Settings"]
    property bool shown: true
    property Item ground         // what it hangs over
    signal chosen(int index)

    readonly property bool pointed: hover.hovered
    // At a desk it is the size of a window's own controls.
    readonly property real inset: Theme.couch ? 8 : 6
    readonly property real tabHeight: Theme.couch ? 66 : 52
    readonly property real tabRadius: tabHeight / 2 // and the bar's own runs along it
    width: row.width + inset * 2
    height: tabHeight + inset * 2
    y: (Theme.couch ? 32 : 28) - (height + 60) * (1 - slide.value)
    Spring { id: slide; to: bar.shown ? 1 : 0; response: App.reduced ? 0.09 : 0.42; damping: 1 }
    visible: slide.value > 0.01

    // What lies under the bar is not pointed at through it.
    HoverHandler { id: hover; blocking: true }
    RectangularShadow { anchors.fill: parent; radius: bar.tabRadius + bar.inset; blur: 32; offset.y: 6; color: "#33000000" }
    // Whatever passes under it shows through, so only the strip it covers is copied.
    Under { id: strip; sourceItem: bar.ground; sourceRect: Qt.rect(bar.x - 60, 0, bar.width + 120, bar.height + 90); detail: 0.5; live: bar.visible }
    Glass { anchors.fill: parent; radius: bar.tabRadius + bar.inset; under: strip; shade: "#101011"; tint: 0.2; lift: 0.05; soft: 1.6; most: 0.3 }

    // The selected tab's drop of glass flows from one to the next.
    Lens {
        id: drop
        readonly property Item tab: tabs.made > bar.current ? tabs.itemAt(bar.current) : null
        span: tab && tab.width > 0 ? Qt.point(row.x + tab.x, row.x + tab.x + tab.width) : Qt.point(0, 0)
        inset: bar.inset
        lit: !!tab && tab.lit
        under: strip
        sheen: Qt.vector3d(gleam.amount, gleam.head, gleam.run)
    }
    // The pointer's own patch goes along under the words, and into the drop where they meet.
    Glide { on: App.mouse; other: drop; past: 12; inset: 0; radius: bar.tabRadius; strength: 0.07 }
    // The lights in its edge pass each other whenever it goes somewhere, and when it is pointed at.
    Gleam {
        id: gleam
        property int last
        Component.onCompleted: last = bar.current
        readonly property bool touched: !!drop.tab && drop.tab.lit
        piece: drop.tab
        radius: bar.tabRadius
        alone: true
        lit: bar.visible
        onPieceChanged: if (piece && last !== bar.current) { swap(bar.current > last ? 1 : -1); last = bar.current; }
        onTouchedChanged: if (touched && last === bar.current && !lead.moving) swap(1)
    }
    Row {
        id: row
        x: bar.inset
        y: bar.inset
        Repeater {
            id: tabs
            property int made: 0 // its count is known before its tabs are there
            onItemAdded: made++
            model: bar.names
            Press {
                id: tab
                required property int index
                required property string modelData
                label: modelData
                landing: index === bar.current
                width: words.implicitWidth + (Theme.couch ? 68 : 54)
                height: bar.tabHeight
                followsPointer: false
                readonly property bool glides: true
                // The arrows choose as they go, as a tab bar does; the pointer has to press.
                onActiveFocusChanged: if (activeFocus && !App.mouse) bar.chosen(index)
                onClicked: bar.chosen(index)
                Accessible.role: Accessible.PageTab
                Accessible.selected: index === bar.current
                Words {
                    id: words
                    anchors.centerIn: parent
                    text: tab.modelData
                    size: Theme.couch ? Theme.body : 26
                    weight: Font.DemiBold
                    color: Theme.mix(Theme.secondary, Theme.primary, Math.max(under, near.value))
                    scale: 1 + 0.07 * under * drop.up // as seen through the drop
                    // Follows the drop as it passes.
                    readonly property real under: tab.width > 0 ? Math.max(0, 1 - Math.abs(drop.middle - row.x - tab.x - tab.width / 2) / tab.width) : 0
                    Spring { id: near; to: tab.marked ? 1 : 0; response: App.reduced ? 0.09 : 0.22; damping: 1 }
                }
            }
        }
    }
}
