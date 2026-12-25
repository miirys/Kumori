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
    signal moved(real v)
    readonly property real part: Math.max(0, Math.min(1, (value - from) / (to - from)))
    readonly property color ink: Theme.mix(Theme.primary, Theme.ink, platter.amount)

    height: 76
    z: lit ? 1 : 0
    scale: App.reduced ? 1 : 1 + 0.02 * lift.value
    Accessible.role: Accessible.Slider
    Spring { id: lift; to: slide.lit ? 1 : 0; response: 0.44; damping: 0.84 }

    function put(v) {
        const next = Math.max(from, Math.min(to, Math.round(v / step) * step));
        if (next !== value || idle) moved(next);
    }
    Keys.onLeftPressed: put(value - step)
    Keys.onRightPressed: put(value + step)

    Rectangle { anchors.fill: parent; radius: Theme.buttonRadius; color: "#1fffffff" }
    Platter { id: platter; on: slide.lit }
    Item {
        id: line
        x: 34
        width: parent.width - 68
        height: parent.height
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 8; radius: 4; color: slide.ink; opacity: 0.22 }
        Rectangle { visible: !slide.idle; anchors.verticalCenter: parent.verticalCenter; width: knob.x + knob.width / 2; height: 8; radius: 4; color: slide.ink }
        Rectangle { id: knob; opacity: slide.idle ? 0.4 : 1; anchors.verticalCenter: parent.verticalCenter; x: slide.part * parent.width - width / 2; width: 30; height: 30; radius: 15; color: slide.ink }
    }
    MouseArea {
        anchors.fill: parent
        property real turned: 0
        function follow(x) { slide.put(slide.from + (x - line.x) / line.width * (slide.to - slide.from)); }
        onPressed: e => { slide.forceActiveFocus(Qt.MouseFocusReason); follow(e.x); }
        onPositionChanged: e => { if (pressed) follow(e.x); }
        onWheel: e => {
            turned += e.angleDelta.y;
            const steps = Math.trunc(turned / 120);
            turned -= steps * 120;
            if (steps) slide.put(slide.value + steps * slide.step);
        }
        preventStealing: true
    }
}
