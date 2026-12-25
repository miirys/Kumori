import QtQuick
import Kumori

// The art of the game last looked at, frosted, darkened and drifting, behind everything. A new
// one fades in over the old, which stays whole until it is covered.
Item {
    id: ambient
    property var game: Nav.backdrop
    property bool covered: false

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
        cache: false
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

    // One slow breath across half a minute, there and back. It holds still when nobody is here, and
    // on a graphics chip that has enough to do.
    property real clock: 0
    Timer {
        interval: 50
        repeat: true
        running: App.rich && ambient.visible && !ambient.covered && App.awake && !App.reduced && ambient.stack.length > 0
        onTriggered: ambient.clock = (ambient.clock + 0.05) % 56
    }
    readonly property real breath: { const t = clock < 28 ? clock / 28 : 2 - clock / 28; return 0.5 - 0.5 * Math.cos(Math.PI * t); }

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
        readonly property vector3d drift: Qt.vector3d(36 - 72 * ambient.breath, -14 + 28 * ambient.breath, 1 + 0.07 * ambient.breath)
    }
}
