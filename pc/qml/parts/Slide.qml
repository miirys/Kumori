import QtQuick
import Kumori

// A value picked along a line. The arrows and a controller go step by step, the pointer drags, and
// the wheel does both ways.
Press {
    id: slide
    property real from: 0
    property real to: 100
    property real step: 1
    property real value: from
    property bool idle: false       // the value is not what counts now, so its mark is faint
    // With a title it is a row in a list: the title, the line, and what it is set to.
    property string title
    property string said
    property bool below: false      // the line goes under both, as wide as the row
    property real textSize: Theme.body
    property real rest: from        // where it changes nothing. The line is filled from there, and it is easy to land on
    property real stride: step      // how far an arrow goes at a time while it is held
    property var tone: null         // the colour of a value, where the line shows what is picked along it
    property color soft: Theme.tertiary
    property var under: null        // what the glass around it looks through
    signal moved(real v)
    readonly property real part: Math.max(0, Math.min(1, (value - from) / (to - from)))
    readonly property real home: Math.max(0, Math.min(1, (rest - from) / (to - from)))
    readonly property bool inner: home > 0 && home < 1
    readonly property color ink: title || under ? Theme.primary : Theme.mix(Theme.primary, Theme.ink, platter.amount)

    readonly property bool glides: title !== ""
    height: below ? 104 : 76
    z: lit ? 1 : 0
    scale: App.reduced ? 1 : 1 + (title ? 0 : 0.02 * lift.value)
    Accessible.role: Accessible.Slider
    Spring { id: lift; to: slide.lit ? 1 : 0; response: 0.44; damping: 0.84 }

    function along(part) { return tone ? tone(from + part * (to - from)) : ink; }
    function put(v) {
        const next = Math.max(from, Math.min(to, Math.round(v / step) * step));
        if (next !== value || idle) moved(next);
    }
    // Held, an arrow goes further each time, and stops where nothing is changed.
    function go(way, held) {
        const next = value + way * (held ? stride : step);
        put(inner && (rest - value) * way > 0 && (rest - next) * way < 0 ? rest : next);
    }
    // Under the pointer the values near that place lie closer together, so it settles there.
    function drawn(v) {
        const near = 0.05 * (to - from), off = v - rest;
        return inner && Math.abs(off) < near ? rest + off * Math.abs(off) / near : v;
    }
    // At either end the arrow goes on to what lies beside it.
    Keys.onLeftPressed: e => { if (value <= from && !idle) e.accepted = false; else go(-1, e.isAutoRepeat); }
    Keys.onRightPressed: e => { if (value >= to && !idle) e.accepted = false; else go(1, e.isAutoRepeat); }

    Rectangle { visible: !slide.title; anchors.fill: parent; radius: height / 2; color: slide.under ? "#38000000" : "#1affffff" }
    Platter { id: platter; on: slide.lit && !slide.title; quiet: slide.title !== "" || !!slide.under; radius: slide.title ? 18 : slide.height / 2; anchors.margins: slide.title ? 6 : 0 }
    Words { id: called; visible: slide.title !== ""; x: 28; y: slide.below ? 14 : Math.round((parent.height - height) / 2); text: slide.title; size: slide.textSize; weight: Font.Medium }
    Words { visible: slide.title !== ""; anchors.right: parent.right; anchors.rightMargin: 28; y: called.y; text: slide.said; size: slide.textSize; color: slide.soft; font.features: ({ "tnum": 1 }) }
    Item {
        id: line
        x: slide.below ? 28 : slide.title ? parent.width - 154 - width : 34
        y: slide.below ? 21 + slide.textSize : 0
        width: slide.below ? parent.width - 56 : slide.title ? Math.min(460, parent.width - 154 - 28 - called.implicitWidth - 36) : parent.width - 68
        height: parent.height - y - (slide.below ? 10 : 0)
        // From step to step it glides.
        Spring { id: glide; to: slide.part; response: 0.2; damping: 1 }
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 8; radius: 4; color: slide.ink; opacity: 0.22; visible: !slide.tone }
        Loader { active: !!slide.tone; anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 8; sourceComponent: Rectangle {
            radius: 4
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: slide.along(0) }
                GradientStop { position: 1 / 6; color: slide.along(1 / 6) }
                GradientStop { position: 2 / 6; color: slide.along(2 / 6) }
                GradientStop { position: 3 / 6; color: slide.along(3 / 6) }
                GradientStop { position: 4 / 6; color: slide.along(4 / 6) }
                GradientStop { position: 5 / 6; color: slide.along(5 / 6) }
                GradientStop { position: 1; color: slide.along(1) }
            }
        } }
        Rectangle { visible: slide.inner; anchors.verticalCenter: parent.verticalCenter; x: line.spot(slide.home) - width / 2; width: 4; height: 18; radius: 2; color: slide.ink; opacity: 0.4 }
        readonly property real tip: knob.x + knob.width / 2
        readonly property real root: slide.inner ? spot(slide.home) : 0
        function spot(part) { return slide.below ? knob.width / 2 + part * (width - knob.width) : part * width; }
        Rectangle { visible: !slide.idle && !slide.tone; anchors.verticalCenter: parent.verticalCenter; x: Math.min(line.root, line.tip); width: Math.abs(line.tip - line.root); height: 8; radius: 4; color: slide.ink }
        Rectangle { id: knob; opacity: slide.idle ? 0.4 : 1; anchors.verticalCenter: parent.verticalCenter; x: slide.below ? glide.value * (parent.width - width) : glide.value * parent.width - width / 2; width: slide.under ? 44 : 30; height: 30; radius: 15; color: slide.ink
            Rectangle { visible: !!slide.tone; anchors.centerIn: parent; width: 18; height: 18; radius: 9; color: slide.along(glide.value) }
        }
    }
    MouseArea {
        // The line and no more: a press on its name must not turn it all the way down.
        x: line.x - 18
        y: line.y
        width: line.width + 36
        height: line.height
        property real turned: 0
        function follow(x) { const half = slide.below ? knob.width / 2 : 0; slide.put(slide.drawn(slide.from + (x - 18 - half) / (line.width - 2 * half) * (slide.to - slide.from))); }
        onPressed: e => { slide.forceActiveFocus(Qt.MouseFocusReason); follow(e.x); }
        onPositionChanged: e => { if (pressed) follow(e.x); }
        onWheel: e => {
            if (slide.title) { e.accepted = false; return; } // the page scrolls
            turned += e.angleDelta.y;
            const steps = Math.trunc(turned / 120);
            turned -= steps * 120;
            if (steps) slide.put(slide.value + steps * slide.step);
        }
        preventStealing: true
    }
}
