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
    readonly property var names: sony ? ({ lt: "L2", rt: "R2", lb: "L1", rb: "R1", n: "△", s: "×", w: "□", e: "○" })
        : nintendo ? ({ lt: "ZL", rt: "ZR", lb: "L", rb: "R", n: "X", s: "B", w: "Y", e: "A" })
        : ({ lt: "LT", rt: "RT", lb: "LB", rb: "RB", n: "Y", s: "A", w: "X", e: "B" })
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
    width: parent ? parent.width : 0
    height: 532 * drawing.scale

    // Said in words as well, and kept a moment after it is let go of, so that a tap can be read.
    readonly property string held: {
        const n = names, face = sony ? ["Cross", "Circle", "Square", "Triangle"] : [n.s, n.e, n.w, n.n];
        const all = [[0x1000, face[0]], [0x2000, face[1]], [0x4000, face[2]], [0x8000, face[3]], [1, "D-pad up"], [2, "D-pad down"], [4, "D-pad left"], [8, "D-pad right"], [0x100, n.lb], [0x200, n.rb],
            [0x20, sony ? "Create" : nintendo ? "Minus" : "View"], [0x10, sony ? "Options" : nintendo ? "Plus" : "Menu"], [0x400, sony ? "PS" : nintendo ? "Home" : "Guide"], [0x40, "L3"], [0x80, "R3"]].filter(b => buttons & b[0]).map(b => b[1]);
        if (lt > 0) all.push(n.lt);
        if (rt > 0) all.push(n.rt);
        if (Math.hypot(lx, ly) > 0) all.push("Left stick");
        if (Math.hypot(rx, ry) > 0) all.push("Right stick");
        return all.join(", ");
    }
    property string said
    onHeldChanged: if (held) said = held

    Item {
        id: drawing
        width: 1276; height: 532
        transformOrigin: Item.TopLeft
        scale: Math.min(1, picture.width / width)
        x: (picture.width - width * scale) / 2

        Words {
            x: 28; y: 28; width: 1220
            text: picture.said || "Press anything"
            size: Theme.heading; weight: Font.Bold
            color: Theme.mix(Theme.tertiary, Theme.primary, saying.value)
            Spring { id: saying; to: picture.held ? 1 : 0; response: App.reduced ? 0.08 : to ? 0.1 : 0.5; damping: 1 }
        }
        Lever { x: 28; label: picture.names.lt; amount: picture.lt }
        Field { x: 28 + 96 + 24; label: "L3"; bit: 0x40; dx: picture.lx; dy: picture.ly }
        Field { x: 1276 - 28 - 96 - 24 - width; label: "R3"; bit: 0x80; dx: picture.rx; dy: picture.ry }
        Lever { x: 1276 - 28 - width; label: picture.names.rt; amount: picture.rt }

        Item {
            x: 480; y: 124; width: 316; height: 300
            Key { width: 146; height: 50; label: picture.names.lb; bit: 0x100 }
            Key { anchors.right: parent.right; width: 146; height: 50; label: picture.names.rb; bit: 0x200 }
            Cross { width: 146; height: 146; y: 77 }
            Diamond { width: 146; height: 146; across: 54; y: 77; anchors.right: parent.right }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                spacing: 16
                Key { width: 64; height: 50; symbol: "copy"; bit: 0x20 }
                Key { width: 64; height: 50; symbol: "game-controller"; bit: 0x400 }
                Key { width: 64; height: 50; symbol: "list"; bit: 0x10 }
            }
        }
    }

    component Figure: Words {
        property bool live: false
        size: Theme.shelf
        weight: Font.DemiBold
        color: live ? Theme.primary : Theme.tertiary
        font.features: ({ "tnum": 1 })
    }
    component Axis: Row {
        property string name
        property real at
        spacing: 10
        Words { text: parent.name; size: Theme.caption; weight: Font.DemiBold; color: Theme.tertiary; anchors.baseline: figure.baseline }
        Figure { id: figure; width: 106; live: Math.round(parent.at * 100) !== 0; text: String(Math.round(parent.at * 100)).replace("-", "\u2212") }
    }
    component Name: Words { width: 96; horizontalAlignment: Text.AlignHCenter; size: Theme.caption; weight: Font.DemiBold }
    // A trigger, as tall as the field beside it.
    component Lever: Item {
        id: lever
        required property string label
        required property real amount
        y: 124
        width: 96; height: 300
        readonly property real part: Math.max(0, Math.min(1, amount))
        // Its name is pushed up by the surface at first and goes under it once there is room.
        property bool under: false
        property real was: 0
        onPartChanged: {
            if (part > 0.21) under = true; else if (part < 0.18) under = false;
            slosh.push((part - was) * 620);
            was = part;
        }
        Spring { id: side; to: lever.under ? 1 : 0; response: App.reduced ? 0.08 : 0.16; damping: 0.8 }
        Spring { id: slosh; to: 0; response: 0.34; damping: 0.36; near: 0.05 }
        // All the way in, it knocks against its stop.
        Spring { id: stop; to: lever.part > 0.985 ? 1 : 0; response: to ? 0.13 : 0.3; damping: 0.45 }
        readonly property real foot: height - 14 - Math.max(0, height * Math.min(0.21, part) - 6) * (1 - side.value)
        readonly property real knock: App.reduced ? 0 : 5 * stop.value
        transform: Translate { y: lever.knock }
        Rectangle { anchors.fill: parent; radius: 24; color: Qt.rgba(0, 0, 0, 0.42) }
        ShaderEffect {
            anchors.fill: parent
            visible: lever.part > 0
            fragmentShader: "qrc:/shaders/lever.frag.qsb"
            readonly property size size: Qt.size(width, height)
            readonly property real level: lever.part
            readonly property real swell: Math.max(-16, Math.min(16, slosh.value))
            readonly property real corner: 24
        }
        Name { y: lever.foot - height; text: lever.label; color: Theme.mix(Theme.primary, Theme.ink, side.value) }
        Figure { y: lever.height + 22 - lever.knock; x: (lever.width - width) / 2; text: Math.round(lever.amount * 100) + "%"; live: lever.amount > 0 }
    }
    // A stick in its gate: the cap slides to where the controller says. A spring takes it the last few
    // points, so let go of it swings once through the middle. The numbers are never eased.
    component Field: Item {
        id: field
        required property string label
        required property int bit
        required property real dx
        required property real dy
        readonly property real reach: Math.hypot(dx, dy)
        // Some pads report full travel on both axes in a corner.
        readonly property real tx: dx / Math.max(1, reach)
        readonly property real ty: -dy / Math.max(1, reach)
        y: 124
        width: 300; height: 300
        Rectangle { anchors.fill: parent; radius: 24; color: Qt.rgba(0, 0, 0, 0.42) }
        Spring { id: leanX; to: field.tx; response: 0.22; damping: 0.42 }
        Spring { id: leanY; to: field.ty; response: 0.22; damping: 0.42 }
        // Its speed draws it out a very little, and it is round again as it stops.
        Spring { id: goX; to: field.tx; response: 0.08; damping: 1 }
        Spring { id: goY; to: field.ty; response: 0.08; damping: 1 }
        readonly property point pull: {
            const vx = goX.speed, vy = goY.speed, v = Math.hypot(vx, vy);
            if (v < 0.05 || App.reduced) return Qt.point(0, 0);
            const s = Math.min(0.055, 0.004 * v) * Math.max(0, 1 - reach) / (v * v); // round along the edge
            return Qt.point(s * (vx * vx - vy * vy), s * 2 * vx * vy);
        }
        Spring { id: strainX; to: field.pull.x; response: 0.17; damping: 0.45 }
        Spring { id: strainY; to: field.pull.y; response: 0.17; damping: 0.45 }
        // Where it was a moment ago, for the light that trails along the edge.
        Spring { id: wasX; to: field.tx; response: 0.24; damping: 1 }
        Spring { id: wasY; to: field.ty; response: 0.24; damping: 1 }
        property bool touching: false
        onReachChanged: if (reach > 0.985) touching = true; else if (reach < 0.95) touching = false
        property point way: Qt.point(0, 1)
        onTxChanged: aim()
        onTyChanged: aim()
        function aim() { if (reach > 0.9) way = Qt.point(tx / Math.min(1, reach), ty / Math.min(1, reach)); }
        Spring { id: contact; to: field.touching ? 1 : 0; response: to ? 0.09 : 0.4; damping: 1 }
        Hold { id: click; bit: field.bit }
        Give { id: sink; bit: field.bit }
        Clock { id: ripple; rate: 2.4 }
        readonly property bool clicked: picture.buttons & bit
        onClickedChanged: if (clicked && !App.reduced) ripple.start()

        ShaderEffect {
            id: stick
            anchors.fill: parent
            fragmentShader: "qrc:/shaders/stick.frag.qsb"
            readonly property size size: Qt.size(width, height)
            readonly property real gate: 132
            readonly property real cap: 58
            readonly property real room: 70
            readonly property point at: Qt.point(room * (0.82 * field.tx + 0.18 * leanX.value), room * (0.82 * field.ty + 0.18 * leanY.value))
            readonly property point lean: Qt.point(leanX.value, leanY.value)
            readonly property point strain: Qt.point(strainX.value, strainY.value)
            readonly property point way: field.way
            readonly property real drag: Math.max(-1.3, Math.min(1.3, Math.atan2(way.x * wasY.value - way.y * wasX.value, way.x * wasX.value + way.y * wasY.value)))
            readonly property real edge: contact.value
            readonly property real press: sink.value
            readonly property real lit: Math.max(click.value, 0.22 * Math.min(1, field.reach))
            readonly property real wave: ripple.time < 1 ? ripple.time : 0
        }
        Words {
            x: (field.width - width) / 2 + stick.at.x
            y: (field.height - height) / 2 + stick.at.y
            text: field.label; size: Theme.caption; weight: Font.DemiBold
            color: Theme.mix(Theme.primary, Theme.ink, click.value)
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            y: field.height + 22
            spacing: 12
            Axis { name: "X"; at: field.dx }
            Axis { name: "Y"; at: field.dy }
        }
    }

    // Down at once, and up a little slower, so that a quick tap is still seen.
    component Hold: Spring {
        required property int bit
        to: picture.buttons & bit ? 1 : 0
        response: App.reduced ? 0.08 : to ? 0.1 : 0.26
        damping: 1
    }
    // How far it is pushed in: down at once, and back up past where it was before it rests.
    component Give: Spring {
        required property int bit
        to: picture.buttons & bit ? 1 : 0
        response: to ? 0.11 : 0.34
        damping: to ? 0.8 : 0.42
    }
    component Key: Rectangle {
        id: key
        property string label
        property string symbol
        required property int bit
        readonly property color ink: Theme.mix(Theme.primary, Theme.ink, press.value)
        width: 60; height: 44
        radius: 14
        color: Theme.mix(Qt.rgba(1, 1, 1, 0.13), Theme.primary, press.value)
        scale: App.reduced ? 1 : 1 - 0.08 * sink.value
        Hold { id: press; bit: key.bit }
        Give { id: sink; bit: key.bit }
        Words { anchors.centerIn: parent; text: key.label; size: Theme.caption; weight: Font.DemiBold; color: key.ink }
        Icon { anchors.centerIn: parent; name: key.symbol; size: 28; color: key.ink }
    }
    // A round one, made of what the knob of a switch is made of.
    component Cap: ShaderEffect {
        property real across: 60
        property real lit: 0
        width: across + 12; height: across + 12
        fragmentShader: "qrc:/shaders/knob.frag.qsb"
        readonly property real radius: across / 2
        readonly property real along: width / 2
        readonly property real turned: 0.8 * (1 - lit)
        readonly property size size: Qt.size(width, height)
    }
    component Face: Item {
        id: face
        required property string label
        required property int bit
        property real across: 62
        width: across; height: across
        scale: App.reduced ? 1 : 1 - 0.11 * sink.value
        Hold { id: press; bit: face.bit }
        Give { id: sink; bit: face.bit }
        Cap { anchors.centerIn: parent; across: face.across; lit: press.value }
        Words { anchors.centerIn: parent; text: face.label; size: Theme.body; weight: Font.DemiBold; color: Theme.mix(Theme.primary, Theme.ink, press.value) }
    }
    component Diamond: Item {
        property real across: 62
        width: 170; height: 170
        Face { across: parent.across; anchors.horizontalCenter: parent.horizontalCenter; label: picture.names.n; bit: 0x8000 }
        Face { across: parent.across; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; label: picture.names.s; bit: 0x1000 }
        Face { across: parent.across; anchors.verticalCenter: parent.verticalCenter; label: picture.names.w; bit: 0x4000 }
        Face { across: parent.across; anchors.verticalCenter: parent.verticalCenter; anchors.right: parent.right; label: picture.names.e; bit: 0x2000 }
    }
    component Caret: Icon {
        required property real on
        property point to
        name: "caret-up"; size: 26
        color: Theme.mix(Theme.secondary, Theme.ink, on)
        x: parent.width / 2 - width / 2 + to.x * parent.width * 0.33
        y: parent.height / 2 - height / 2 + to.y * parent.height * 0.33
    }
    component Cross: ShaderEffect {
        id: cross
        width: 164; height: 164
        fragmentShader: "qrc:/shaders/cross.frag.qsb"
        readonly property size size: Qt.size(width, height)
        readonly property real arm: width / 6.1
        readonly property real corner: 13
        readonly property vector4d held: Qt.vector4d(up.value, down.value, left.value, right.value)
        Hold { id: up; bit: 1 }
        Hold { id: down; bit: 2 }
        Hold { id: left; bit: 4 }
        Hold { id: right; bit: 8 }
        // It rocks on its middle, down on the side that is pressed.
        Spring { id: rockX; to: picture.buttons & 8 ? 1 : picture.buttons & 4 ? -1 : 0; response: to ? 0.14 : 0.36; damping: to ? 0.7 : 0.4 }
        Spring { id: rockY; to: picture.buttons & 2 ? 1 : picture.buttons & 1 ? -1 : 0; response: to ? 0.14 : 0.36; damping: to ? 0.7 : 0.4 }
        transform: [
            Rotation { origin.x: cross.width / 2; origin.y: cross.height / 2; axis { x: 0; y: 1; z: 0 } angle: App.reduced ? 0 : 28 * rockX.value },
            Rotation { origin.x: cross.width / 2; origin.y: cross.height / 2; axis { x: 1; y: 0; z: 0 } angle: App.reduced ? 0 : -28 * rockY.value }
        ]
        Caret { on: up.value; to: Qt.point(0, -1) }
        Caret { on: down.value; to: Qt.point(0, 1); rotation: 180 }
        Caret { on: left.value; to: Qt.point(-1, 0); rotation: -90 }
        Caret { on: right.value; to: Qt.point(1, 0); rotation: 90 }
    }
}
