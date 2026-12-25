import QtQuick
import Kumori

// Everything the game would see from the controller: sticks, triggers, and each button lit while
// it is held.
Rectangle {
    id: picture
    property int buttons: 0
    property real lx: 0
    property real ly: 0
    property real rx: 0
    property real ry: 0
    property real lt: 0
    property real rt: 0
    readonly property var names: [["A", 0x1000], ["B", 0x2000], ["X", 0x4000], ["Y", 0x8000], ["LB", 0x100], ["RB", 0x200],
        ["\u2191", 1], ["\u2193", 2], ["\u2190", 4], ["\u2192", 8], ["Menu", 0x10], ["Options", 0x20], ["Home", 0x400]]
    width: parent ? parent.width : 0
    height: column.height + 64
    radius: 18
    color: "#12ffffff"
    Accessible.role: Accessible.Graphic
    Accessible.name: "Input test"

    Connections {
        target: App.pads
        function onStateChanged(slot, buttons, lx, ly, rx, ry, lt, rt) {
            picture.buttons = buttons;
            picture.lx = lx; picture.ly = ly; picture.rx = rx; picture.ry = ry; picture.lt = lt; picture.rt = rt;
        }
    }
    Column {
        id: column
        x: 28
        y: 32
        spacing: 36
        Row {
            spacing: 56
            Stick { label: "L"; dx: picture.lx; dy: picture.ly; clicked: picture.buttons & 0x40 }
            Stick { label: "R"; dx: picture.rx; dy: picture.ry; clicked: picture.buttons & 0x80 }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 22
                Pull { label: "LT"; amount: picture.lt }
                Pull { label: "RT"; amount: picture.rt }
            }
        }
        Row {
            spacing: 28
            Repeater {
                model: picture.names.length
                Words {
                    required property int index
                    readonly property bool held: picture.buttons & picture.names[index][1]
                    text: picture.names[index][0]
                    size: Theme.callout - 3
                    weight: Font.DemiBold
                    opacity: held ? 1 : 0.24
                    scale: App.reduced ? 1 : 1 + 0.12 * swell.value
                    Spring { id: swell; to: parent.held ? 1 : 0; response: 0.18; damping: 0.8 }
                }
            }
        }
    }
    component Stick: Column {
        id: stick
        property string label
        property real dx
        property real dy
        property bool clicked
        spacing: 14
        Rectangle {
            width: 150
            height: 150
            radius: 75
            color: "#12ffffff"
            Rectangle {
                width: 36
                height: 36
                radius: 18
                x: 57 + stick.dx * 57
                y: 57 - stick.dy * 57
                scale: 1 + 0.3 * click.value
                Spring { id: click; to: stick.clicked ? 1 : 0; response: 0.18; damping: 0.8 }
            }
        }
        Words { anchors.horizontalCenter: parent.horizontalCenter; text: stick.label; size: Theme.caption; weight: Font.DemiBold; color: Theme.tertiary }
    }
    component Pull: Row {
        id: pull
        property string label
        property real amount
        spacing: 20
        Words { width: 48; text: pull.label; size: Theme.caption; weight: Font.DemiBold; color: Theme.tertiary }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 352
            height: 14
            radius: 7
            color: "#12ffffff"
            Rectangle { width: Math.max(14, parent.width * pull.amount); height: 14; radius: 7; visible: pull.amount > 0 }
        }
    }
}
