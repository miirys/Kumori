import QtQuick
import QtQuick.Effects
import Kumori

// What marks the chosen one of several: a drop of clear glass. On its way to another it reaches
// ahead and is drawn out, lifts off what it lies on, and then gathers itself again.
Item {
    id: lens
    property point span: Qt.point(0, 0) // where it belongs in its parent: from, to
    property bool upright: false        // goes up and down, not left and right
    property real inset: 0              // from the parent's edges, across the way it goes
    property real radius: -1            // else round
    property bool lit: false            // focus is on it
    property bool held: false           // follows the pointer
    property var under: null
    property var over: null
    property real lift: 0.13
    property vector4d sheen: Qt.vector4d(0, 0, 0, 0) // from a Gleam
    readonly property bool glides: false // no row for a Glide beside it
    readonly property real from: near.value
    readonly property real to: far.value
    readonly property real middle: (near.value + far.value) / 2
    readonly property real up: rise.value
    property bool placed: false
    property bool ready: false // where it belongs is not known at once: rows are laid out a little later
    Timer { interval: 150; running: lens.placed; onTriggered: lens.ready = true }

    onSpanChanged: place()
    Component.onCompleted: place()
    function place() {
        if (span.y - span.x < 1) return;
        if (!ready || App.reduced) { placed = true; near.snap(span.x); far.snap(span.y); return; }
        const on = span.x + span.y > near.to + far.to;
        // The end that leads is quick, the one that follows takes its time.
        const quick = held ? 0.14 : 0.27, slow = held ? 0.24 : 0.44;
        near.response = on ? slow : quick;
        far.response = on ? quick : slow;
        near.to = span.x;
        far.to = span.y;
    }
    Spring { id: near; damping: 0.8; near: 0.05 }
    Spring { id: far; damping: 0.8; near: 0.05 }
    readonly property bool away: Math.abs(near.value - near.to) + Math.abs(far.value - far.to) > 6
    Spring { id: rise; to: !App.reduced && (lens.away || lens.held) ? 1 : 0; response: 0.34; damping: 0.72; near: 0.002 }
    Spring { id: shine; to: lens.lit ? 1 : 0; response: App.reduced ? 0.09 : 0.3; damping: 1 }

    readonly property real across: (upright ? parent.width : parent.height) - inset * 2
    readonly property real along: Math.max(Math.min(across, span.y - span.x) * 0.7, to - from)
    // Drawn out it is thinner, lifted it is larger.
    readonly property real thin: App.reduced ? 0 : Math.max(-0.05, Math.min(0.16, ((to - from) / Math.max(1, span.y - span.x) - 1) * 0.22)) * (upright ? 0.3 : 1)
    readonly property real grown: rise.value * (upright ? 2 : 4)
    readonly property real wide: across * (1 - thin) + grown * 2
    x: upright ? inset + (across - wide) / 2 : middle - along / 2 - grown
    y: upright ? middle - along / 2 - grown : inset + (across - wide) / 2
    width: upright ? wide : along + grown * 2
    height: upright ? along + grown * 2 : wide
    visible: placed
    readonly property real curve: radius >= 0 ? radius + grown : Math.min(width, height) / 2

    RectangularShadow {
        anchors.fill: parent
        radius: lens.curve
        blur: 22
        offset.y: 5
        color: Qt.rgba(0, 0, 0, 0.34 * Math.min(1, Math.max(rise.value, shine.value)))
        visible: !!lens.under && (rise.value > 0.01 || shine.value > 0.01)
    }
    Glass {
        visible: !!lens.under
        anchors.fill: parent
        radius: lens.curve
        under: lens.under
        over: lens.over
        tint: lens.over ? 0.4 : 0
        lift: lens.lift - 0.05 * rise.value
        open: 0.4 + 0.5 * Math.max(0, Math.min(1, rise.value))
        glow: shine.value
        rim: 1.1 + 0.5 * rise.value
        most: 0.42
        sheen: lens.sheen
        soft: 1
    }
    Rectangle { visible: !lens.under; anchors.fill: parent; radius: lens.curve; color: Qt.rgba(1, 1, 1, 0.16 + 0.16 * shine.value) }
}
