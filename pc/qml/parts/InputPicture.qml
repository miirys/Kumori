import QtQuick
import Kumori

// Everything the game would see from the controller: sticks, triggers, and each button lit while
// it is held.
Item {
    id: picture
    property int buttons: 0
    property real lx: 0
    property real ly: 0
    property real rx: 0
    property real ry: 0
    property real lt: 0
    property real rt: 0
    width: parent ? parent.width : 0
    height: column.height + 64
    Accessible.role: Accessible.Graphic
    Accessible.name: "Input test"

    Connections {
        target: App.pads
        function onStateChanged(slot, buttons, lx, ly, rx, ry, lt, rt) {
            picture.buttons = buttons;
            picture.lx = lx; picture.ly = ly; picture.rx = rx; picture.ry = ry; picture.lt = lt; picture.rt = rt;
        }
    }
    // A controller from the front: each part sits where it does in the hand.
    Item {
        id: column
        width: 760
        height: 400
        anchors.horizontalCenter: parent.horizontalCenter
        y: 32
        Pull { x: 90; label: "LT"; amount: picture.lt }
        Pull { x: 490; label: "RT"; amount: picture.rt }
        Key { x: 90; y: 62; width: 180; height: 40; label: "LB"; bit: 0x100 }
        Key { x: 490; y: 62; width: 180; height: 40; label: "RB"; bit: 0x200 }
        Stick { x: 70; y: 126; dx: picture.lx; dy: picture.ly; clicked: picture.buttons & 0x40 }
        Stick { x: 430; y: 250; dx: picture.rx; dy: picture.ry; clicked: picture.buttons & 0x80 }
        Key { x: 232; y: 246; label: "\u2191"; bit: 1 }
        Key { x: 232; y: 342; label: "\u2193"; bit: 2 }
        Key { x: 184; y: 294; label: "\u2190"; bit: 4 }
        Key { x: 280; y: 294; label: "\u2192"; bit: 8 }
        Key { x: 592; y: 118; round: true; label: "Y"; bit: 0x8000 }
        Key { x: 592; y: 218; round: true; label: "A"; bit: 0x1000 }
        Key { x: 542; y: 168; round: true; label: "X"; bit: 0x4000 }
        Key { x: 642; y: 168; round: true; label: "B"; bit: 0x2000 }
        Key { x: 246; y: 170; width: 118; height: 36; label: "Options"; bit: 0x20 }
        Key { x: 396; y: 170; width: 118; height: 36; label: "Menu"; bit: 0x10 }
        Key { x: 332; y: 112; width: 96; height: 40; label: "Home"; bit: 0x400 }
    }
    component Key: Rectangle {
        id: key
        property string label
        property int bit
        property bool round: false
        readonly property bool held: picture.buttons & bit
        width: 46; height: 46
        radius: round ? width / 2 : 12
        color: Qt.rgba(1, 1, 1, 0.08 + 0.87 * press.value)
        scale: App.reduced ? 1 : 1 - 0.07 * press.value
        Spring { id: press; to: key.held ? 1 : 0; response: 0.14; damping: 0.9 }
        Words { anchors.centerIn: parent; text: key.label; size: Theme.caption; weight: Font.DemiBold; color: key.held ? "black" : Theme.secondary }
    }
    component Stick: Rectangle {
        id: stick
        property real dx
        property real dy
        property bool clicked
        width: 130; height: 130; radius: 65
        color: "#14ffffff"
        Rectangle {
            width: 78; height: 78; radius: 39
            x: 26 + stick.dx * 24
            y: 26 - stick.dy * 24
            color: Qt.rgba(1, 1, 1, 0.3 + 0.65 * Math.max(click.value, Math.min(1, Math.hypot(stick.dx, stick.dy)) * 0.5))
            scale: 1 - 0.1 * click.value
            Spring { id: click; to: stick.clicked ? 1 : 0; response: 0.14; damping: 0.9 }
        }
    }
    component Pull: Rectangle {
        id: pull
        property string label
        property real amount
        width: 180; height: 46; radius: 14
        color: "#14ffffff"
        Rectangle { width: Math.max(28, parent.width * pull.amount); height: parent.height; radius: 14; visible: pull.amount > 0.02 }
        Words { anchors.centerIn: parent; text: pull.label; size: Theme.caption; weight: Font.DemiBold; color: pull.amount > 0.55 ? "black" : Theme.secondary }
    }
}
