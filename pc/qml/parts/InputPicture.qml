import QtQuick
import Kumori

// Positions are in the view box of controller.svg. Follow the last pad that moved.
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
    height: face.height * face.scale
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

    Image {
        id: face
        width: 900
        height: 560
        anchors.horizontalCenter: parent.horizontalCenter
        transformOrigin: Item.Top
        scale: Math.min(1.15, picture.width / width, Math.max(0.6, (Theme.h - 520) / height))
        source: "qrc:/assets/controller.svg"
        sourceSize: Theme.pixels(width * scale, height * scale)
        Pull { x: 148; label: picture.sony ? "L2" : picture.nintendo ? "ZL" : "LT"; amount: picture.lt }
        Pull { x: 576; label: picture.sony ? "R2" : picture.nintendo ? "ZR" : "RT"; amount: picture.rt }
        Key { x: 148; y: 72; width: 176; label: picture.sony ? "L1" : picture.nintendo ? "L" : "LB"; bit: 0x100 }
        Key { x: 576; y: 72; width: 176; label: picture.sony ? "R1" : picture.nintendo ? "R" : "RB"; bit: 0x200 }
        Key { x: 423; y: 166; symbol: "game-controller"; bit: 0x400 }
        Key { x: 339; y: 210; symbol: "copy"; bit: 0x20 }
        Key { x: 507; y: 210; symbol: "list"; bit: 0x10 }
        Stick { x: picture.sony ? 288 : 161; y: picture.sony ? 280 : 179; dx: picture.lx; dy: picture.ly; clicked: picture.buttons & 0x40 }
        Stick { x: 482; y: 280; dx: picture.rx; dy: picture.ry; clicked: picture.buttons & 0x80 }
        Item {
            x: picture.sony ? 232 : 358
            y: picture.sony ? 249 : 350
            Key { x: -23; y: -68; width: 46; height: 45; radius: 10; label: "↑"; bit: 1 }
            Key { x: -23; y: 23; width: 46; height: 45; radius: 10; label: "↓"; bit: 2 }
            Key { x: -68; y: -23; width: 45; height: 46; radius: 10; label: "←"; bit: 4 }
            Key { x: 23; y: -23; width: 45; height: 46; radius: 10; label: "→"; bit: 8 }
        }
        Key { x: 642; y: 163; label: picture.sony ? "△" : picture.nintendo ? "X" : "Y"; bit: 0x8000 }
        Key { x: 642; y: 287; label: picture.sony ? "×" : picture.nintendo ? "B" : "A"; bit: 0x1000 }
        Key { x: 580; y: 225; label: picture.sony ? "□" : picture.nintendo ? "Y" : "X"; bit: 0x4000 }
        Key { x: 704; y: 225; label: picture.sony ? "○" : picture.nintendo ? "A" : "B"; bit: 0x2000 }
    }

    component Key: Rectangle {
        id: key
        property string label
        property string symbol
        required property int bit
        readonly property bool held: picture.buttons & bit
        width: 54
        height: 54
        radius: height / 2
        readonly property color rest: width > 100 ? "#36383b" : "#18191b"
        color: Theme.mix(rest, Theme.primary, press.value)
        scale: App.reduced ? 1 : 1 - 0.08 * press.value
        Spring { id: press; to: key.held ? 1 : 0; response: App.reduced ? 0.08 : 0.14; damping: 0.9 }
        Words { anchors.centerIn: parent; text: key.label; size: Theme.detail; weight: Font.DemiBold; color: press.value > 0.5 ? "black" : Theme.secondary }
        Icon { anchors.centerIn: parent; name: key.symbol; size: 28; color: press.value > 0.5 ? "black" : Theme.secondary }
    }
    component Stick: Rectangle {
        id: stick
        property real dx
        property real dy
        property bool clicked
        width: 140; height: 140; radius: 70
        color: "#18191b"
        Rectangle {
            width: 86; height: 86; radius: 43
            x: 27 + stick.dx * 26
            y: 27 - stick.dy * 26
            color: Theme.mix(Qt.rgba(0.4, 0.408, 0.42, 1), Theme.primary, stick.clicked ? 1 : Math.hypot(stick.dx, stick.dy) * 0.55)
            scale: App.reduced ? 1 : 1 - 0.1 * click.value
            Spring { id: click; to: stick.clicked ? 1 : 0; response: 0.14; damping: 0.9 }
        }
    }
    component Pull: Rectangle {
        id: pull
        property string label
        property real amount
        width: 176; height: 54; radius: 27
        color: "#292a2c"
        Rectangle { width: parent.width * pull.amount; height: parent.height; radius: 27 }
        Words { anchors.centerIn: parent; text: pull.label; size: Theme.detail; color: pull.amount > 0.5 ? "black" : Theme.secondary }
    }
}
