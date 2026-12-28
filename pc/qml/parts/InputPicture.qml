import QtQuick
import Kumori

// Follow the last pad that moved.
Item {
    id: picture
    property int player: -1
    property int buttons: 0
    property real lx: 0
    property real ly: 0
    property real rx: 0
    property real ry: 0
    property real lt: 0
    property real rt: 0
    readonly property var device: App.pads.list.find(p => p.slot === player) ?? App.pads.list[0]
    readonly property bool sony: device?.kind === "playstation"
    readonly property bool nintendo: device?.kind === "nintendo"
    width: parent ? parent.width : 0
    height: controls.height + 56
    Accessible.role: Accessible.Graphic
    Accessible.name: "Controller inputs"

    Connections {
        target: App.pads
        function onStateChanged(slot, buttons, lx, ly, rx, ry, lt, rt) {
            picture.player = slot;
            picture.buttons = buttons;
            picture.lx = lx; picture.ly = ly; picture.rx = rx; picture.ry = ry;
            picture.lt = lt; picture.rt = rt;
        }
    }

    Column {
        id: controls
        x: 28; y: 28
        width: picture.width - 56
        spacing: Theme.gutter

        Row {
            width: parent.width
            spacing: Theme.section
            Pull { label: picture.sony ? "L2" : picture.nintendo ? "ZL" : "LT"; amount: picture.lt }
            Pull { label: picture.sony ? "R2" : picture.nintendo ? "ZR" : "RT"; amount: picture.rt }
        }
        Item {
            width: parent.width
            height: 64
            Key { width: parent.width / 4; label: picture.sony ? "L1" : picture.nintendo ? "L" : "LB"; bit: 0x100 }
            Row {
                anchors.centerIn: parent
                spacing: Theme.group
                Key { symbol: "copy"; bit: 0x20 }
                Key { symbol: "game-controller"; bit: 0x400 }
                Key { symbol: "list"; bit: 0x10 }
            }
            Key { anchors.right: parent.right; width: parent.width / 4; label: picture.sony ? "R1" : picture.nintendo ? "R" : "RB"; bit: 0x200 }
        }
        Row {
            width: parent.width
            Pad {
                Key { anchors.top: parent.top; anchors.horizontalCenter: parent.horizontalCenter; symbol: "caret-up"; bit: 1 }
                Key { anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; symbol: "caret-up"; rotation: 180; bit: 2 }
                Key { anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; symbol: "caret-up"; rotation: -90; bit: 4 }
                Key { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; symbol: "caret-up"; rotation: 90; bit: 8 }
            }
            Stick { label: "L3"; dx: picture.lx; dy: picture.ly; clicked: picture.buttons & 0x40 }
            Stick { label: "R3"; dx: picture.rx; dy: picture.ry; clicked: picture.buttons & 0x80 }
            Pad {
                Key { anchors.top: parent.top; anchors.horizontalCenter: parent.horizontalCenter; label: picture.sony ? "△" : picture.nintendo ? "X" : "Y"; bit: 0x8000 }
                Key { anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; label: picture.sony ? "×" : picture.nintendo ? "B" : "A"; bit: 0x1000 }
                Key { anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; label: picture.sony ? "□" : picture.nintendo ? "Y" : "X"; bit: 0x4000 }
                Key { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; label: picture.sony ? "○" : picture.nintendo ? "A" : "B"; bit: 0x2000 }
            }
        }
    }

    component Pad: Item {
        default property alias keys: cross.data
        width: controls.width / 4
        height: 216
        Item { id: cross; width: 216; height: 216; anchors.centerIn: parent }
    }
    component Key: Rectangle {
        id: key
        property string label
        property string symbol
        required property int bit
        readonly property color ink: Theme.mix(Theme.primary, Theme.ink, press.value)
        width: 64; height: 64
        radius: symbol || width > height ? Theme.buttonRadius : height / 2
        color: Theme.mix(Theme.grouped, Theme.primary, press.value)
        scale: App.reduced ? 1 : 1 - 0.06 * press.value
        Spring { id: press; to: picture.buttons & key.bit ? 1 : 0; response: App.reduced ? 0.08 : 0.14; damping: 0.9 }
        Words { anchors.centerIn: parent; text: key.label; size: Theme.caption; weight: Font.DemiBold; color: key.ink }
        Icon { anchors.centerIn: parent; name: key.symbol; size: 30; color: key.ink }
    }
    component Reading: Words {
        size: Theme.detail
        color: Theme.secondary
        font.features: ({ "tnum": 1 })
    }
    component Stick: Item {
        id: stick
        required property string label
        required property real dx
        required property real dy
        required property bool clicked
        readonly property real travel: Math.hypot(dx, dy)
        width: controls.width / 4
        height: 216
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 168; height: 168; radius: 84
            color: Theme.ink
            Rectangle {
                // Some pads report full travel on both axes in a corner.
                readonly property real range: (parent.radius - radius) / Math.max(1, stick.travel)
                width: 72; height: 72; radius: 36
                x: parent.radius - radius + stick.dx * range
                y: parent.radius - radius - stick.dy * range
                color: Theme.mix(Theme.placeholder, Theme.primary, stick.clicked ? 1 : stick.travel * 0.4)
                Words { anchors.centerIn: parent; text: stick.label; size: Theme.detail; weight: Font.DemiBold; color: stick.clicked ? Theme.ink : Theme.primary }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            spacing: Theme.group
            Reading { width: 86; text: "X  " + Math.round(stick.dx * 100) }
            Reading { width: 86; text: "Y  " + Math.round(stick.dy * 100) }
        }
    }
    component Pull: Item {
        id: pull
        required property string label
        required property real amount
        width: (controls.width - Theme.section) / 2
        height: 36
        Words { anchors.verticalCenter: parent.verticalCenter; text: pull.label; size: Theme.caption; weight: Font.DemiBold }
        Rectangle {
            x: 60; width: parent.width - x - 92
            anchors.verticalCenter: parent.verticalCenter
            height: 10; radius: 5
            color: Theme.grouped
            Rectangle {
                width: parent.width * Math.max(0, Math.min(1, pull.amount))
                height: parent.height
                radius: Math.min(width, height) / 2
                color: Theme.primary
            }
        }
        Reading { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: Math.round(pull.amount * 100) + "%" }
    }
}
