import QtQuick
import Kumori

// The art of the game last looked at, frosted, darkened and drifting, behind everything. A new
// one fades in over the old, which stays whole until it is covered.
Item {
    id: ambient
    property var game: Nav.backdrop
    property bool covered: false
    property string shown

    onGameChanged: if (game && game.valid) {
        if (shown === "") show(); else dwell.restart();
    }
    Component.onCompleted: if (game && game.valid) show()
    // Flicking along a row must not strobe the whole screen.
    Timer { id: dwell; interval: 260; onTriggered: ambient.show() }

    property var slots: [first, second, third]
    property int busy: 0      // pictures on screen or on their way
    property string waiting
    function show() {
        const art = game.card || game.hero || game.poster;
        if (!art || art === shown) return;
        shown = art;
        if (busy === 3) { waiting = art; return; }
        load(art);
    }
    function load(art) {
        const slot = slots[busy];
        busy++;
        slot.amount = 0;
        slot.source = "image://frost/" + encodeURIComponent(art);
        if (slot.status === Image.Ready) slot.arrive();
    }
    // The newest picture covers everything, so it becomes the first one again.
    function land(slot) {
        const at = slots.indexOf(slot);
        const next = slots.slice(at).concat(slots.slice(0, at));
        for (let i = busy - at; i < 3; ++i) { next[i].amount = 0; next[i].source = ""; }
        slots = next;
        busy -= at;
        if (waiting) { const w = waiting; waiting = ""; load(w); }
    }
    component Slot: Image {
        id: slot
        visible: false
        asynchronous: true
        cache: false
        property real amount: 0
        function arrive() { if (amount === 0 && !up.running) up.start(); }
        onStatusChanged: {
            if (status === Image.Ready) arrive();
            // One that could not load leaves the last one up.
            if (status === Image.Error && ambient.slots[ambient.busy - 1] === slot) { ambient.busy--; ambient.shown = ""; source = ""; }
        }
        NumberAnimation on amount { id: up; running: false; to: 1; duration: App.reduced ? 100 : 1100; easing.type: Easing.InOutQuad; onFinished: ambient.land(slot) }
    }
    Slot { id: first }
    Slot { id: second }
    Slot { id: third }

    // One slow breath across half a minute, there and back. It holds still when nobody is here, and
    // on a graphics chip that has enough to do.
    property real clock: 0
    Timer {
        interval: 50
        repeat: true
        running: App.rich && ambient.visible && !ambient.covered && App.awake && !App.reduced && ambient.busy > 0
        onTriggered: ambient.clock = (ambient.clock + 0.05) % 56
    }
    readonly property real breath: { const t = clock < 28 ? clock / 28 : 2 - clock / 28; return 0.5 - 0.5 * Math.cos(Math.PI * t); }

    ShaderEffect {
        anchors.fill: parent
        blending: false
        fragmentShader: "qrc:/shaders/ambient.frag.qsb"
        readonly property size size: Qt.size(Theme.w, Theme.h)
        readonly property color canvas: Theme.canvas
        readonly property variant first: ambient.slots[0]
        readonly property variant second: ambient.slots[1]
        readonly property variant third: ambient.slots[2]
        readonly property vector4d weights: Qt.vector4d(ambient.slots[0].amount, ambient.slots[1].amount, ambient.slots[2].amount, 0)
        readonly property vector3d drift: Qt.vector3d(36 - 72 * ambient.breath, -14 + 28 * ambient.breath, 1 + 0.07 * ambient.breath)
    }
}
