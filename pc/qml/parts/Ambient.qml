import QtQuick
import Kumori

// What lies behind everything: two soft lights that wander slowly, or, with a dynamic background, the
// art of the game last looked at, frosted and darkened. A new one of those fades in over the old,
// which stays whole until it is covered.
Item {
    id: ambient
    readonly property bool dynamic: App.settings.dynamicBackground
    property var game: dynamic ? Nav.backdrop : null
    property bool covered: false
    readonly property bool moving: visible && (drift.running || kind.moving || first.rising || second.rising || third.rising)

    onGameChanged: if (game && game.valid) { if (wanted === "") show(); else dwell.restart(); }
    Component.onCompleted: if (game && game.valid) show()
    // Flicking along a row must not strobe the whole screen.
    Timer { id: dwell; interval: 260; onTriggered: ambient.show() }

    property string wanted            // the art that should be up, or on its way
    property var stack: []            // pictures on screen, the newest last
    property Slot loading: null
    readonly property var order: stack.concat([first, second, third].filter(s => stack.indexOf(s) < 0))
    property int misses: 0

    function show() {
        const art = game.card || game.hero || game.poster;
        if (!art || art === wanted) return;
        wanted = art;
        misses = 0;
        load();
    }
    function load() {
        if (loading) { loading.source = ""; loading = null; }
        const free = [first, second, third].find(s => stack.indexOf(s) < 0);
        if (!free) return; // the next one to land makes room
        loading = free;
        free.source = "image://frost/" + encodeURIComponent(wanted);
        if (free.status === Image.Ready) arrived(free);
    }
    function arrived(slot) {
        if (slot !== loading) return;
        loading = null;
        misses = 0;
        slot.amount = 0;
        stack = stack.concat([slot]);
        slot.rise();
    }
    // What is on screen stays up, and the picture is asked for again a little later.
    function missed(slot) {
        if (slot !== loading) return;
        loading = null;
        slot.source = "";
        if (++misses <= 3) again.restart();
        else wanted = "";
    }
    Timer { id: again; interval: 2500 * ambient.misses; onTriggered: if (!ambient.loading && ambient.wanted) ambient.load() }
    // A picture that has come up whole hides those under it, wherever they had got to.
    function landed(slot) {
        const at = stack.indexOf(slot);
        if (at < 0) return;
        const under = stack.slice(0, at);
        stack = stack.slice(at);
        for (const s of under) s.clear();
        const top = stack[stack.length - 1];
        if (!loading && !again.running && wanted && top.art !== wanted) load();
    }
    component Slot: Image {
        id: slot
        visible: false
        asynchronous: true
        readonly property alias rising: up.running
        property real amount: 0
        property string art
        function rise() { art = ambient.wanted; up.start(); }
        function clear() { up.stop(); amount = 0; source = ""; }
        onStatusChanged: { if (status === Image.Ready) ambient.arrived(slot); else if (status === Image.Error) ambient.missed(slot); }
        NumberAnimation { id: up; target: slot; property: "amount"; to: 1; duration: App.reduced ? 100 : 1100; easing.type: Easing.InOutQuad; onFinished: ambient.landed(slot) }
    }
    Slot { id: first }
    Slot { id: second }
    Slot { id: third }

    Spring { id: kind; to: ambient.dynamic && ambient.stack.length > 0 ? 1 : 0; response: App.reduced ? 0.09 : 0.9; damping: 1; near: 0.002 }

    // It never comes round to quite the same place. A few steps a second are enough: it is so soft
    // that no single one can be seen. It stops while nobody is there, and sets off and stops gently.
    property real clock: 0
    property real pace: 0
    readonly property bool going: App.rich && App.awake && !App.reduced
    Timer {
        id: drift
        interval: 50
        repeat: true
        running: (ambient.going || App.rich && !App.reduced && ambient.pace > 0.02) && ambient.visible && !ambient.covered
        onTriggered: { ambient.pace += ((ambient.going ? 1 : 0) - ambient.pace) * 0.06; ambient.clock += 0.05 * ambient.pace; }
    }
    function wave(seconds, shift) { return Math.sin(2 * Math.PI * (clock / seconds + (shift || 0))); }

    ShaderEffect {
        anchors.fill: parent
        blending: false
        fragmentShader: "qrc:/shaders/ambient.frag.qsb"
        readonly property size size: Qt.size(Theme.w, Theme.h)
        readonly property color canvas: Theme.canvas
        readonly property variant first: ambient.order[0]
        readonly property variant second: ambient.order[1]
        readonly property variant third: ambient.order[2]
        readonly property vector4d weights: Qt.vector4d(ambient.order[0].amount, ambient.order[1].amount, ambient.order[2].amount, 0)
        readonly property vector3d drift: Qt.vector3d(40 * ambient.wave(31), 18 * ambient.wave(23), 1.035 + 0.035 * ambient.wave(41))
        readonly property real art: kind.value
        readonly property vector4d spots: Qt.vector4d(0.47 + 0.17 * ambient.wave(29), 0.30 + 0.13 * ambient.wave(21), 0.79 - 0.24 * ambient.wave(37), 0.54 - 0.2 * ambient.wave(26))
        readonly property vector2d swell: Qt.vector2d(1 + 0.14 * ambient.wave(17), 1 + 0.2 * ambient.wave(19))
    }
}
