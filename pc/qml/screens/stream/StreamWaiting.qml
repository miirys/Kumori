import QtQuick
import Kumori

// From Play to the first picture: the game, a bar that says how far along it is, one line with what
// is happening now, and Cancel. Then the bar fills, its light goes out into the picture, and the picture
// gives way to the game that is there behind it.
FocusScope {
    id: page
    // As they last were, once it is over.
    property bool queued: false
    property int queue: 0
    property int joined: 0 // where in the queue it began
    property int setupMs: -1
    property bool connecting: false
    property string message
    function read() {
        const p = App.player;
        if (p.phase === Player.Live) { over = true; draw(); return; }
        if (p.phase === Player.None || p.phase === Player.Ended) return;
        if (over) again();
        queued = p.phase === Player.Queued;
        queue = p.queue;
        if (queued) {
            joined = Math.max(joined, queue);
            aim = Math.max(aim, 0.03 + 0.32 * (joined - queue + 1) / Math.max(1, joined));
        }
        if (setupMs < 0 && p.setupMs >= 0) from = aim;
        setupMs = p.setupMs;
        if (p.phase === Player.Connecting && !connecting) since = 0;
        connecting = p.phase === Player.Connecting;
        message = p.message;
    }
    // The stream was lost before this page was gone, and it is needed once more.
    property bool over: false
    function again() {
        over = drawn = connecting = false;
        aim = from = setUp = since = joined = 0;
        setupMs = -1;
        // The game is no longer there to be seen, so it starts back from where the picture is still whole.
        coming.stop();
        gone = Math.min(gone, 0.2);
        coming.to = 0; coming.duration = 300; coming.restart();
        progress.snap(0);
        cancel.forceActiveFocus(Qt.OtherFocusReason);
    }
    Connections { target: App.player; function onPhaseChanged() { page.read(); } }
    Component.onCompleted: { read(); Nav.push(page); cancel.forceActiveFocus(Qt.OtherFocusReason); }
    Component.onDestruction: Nav.pop(page)
    Keys.onEscapePressed: App.player.cancel()
    Keys.onBackPressed: App.player.cancel()

    // ---- How far along it is ----

    // The service only guesses how long a rig takes, so the bar keeps to that for most of the way
    // and then goes slower and slower, but never stands still and never turns back.
    property real aim: 0
    property real from: 0    // where the bar was when a rig began to be set up
    property real setUp: 0   // how much of that time has gone by
    property real since: 0   // seconds in this step
    readonly property real eta: setupMs > 0 ? setupMs / 1000 : 20
    function along(x) { return x < 0.8 ? x : 0.8 + 0.18 * (1 - Math.exp(-(x - 0.8) / 0.18)); }
    FrameAnimation {
        running: page.visible && !page.drawn && page.enabled && !page.queued // a queue only moves when it says so
        onTriggered: {
            const dt = Math.min(frameTime, 0.1);
            page.since += dt;
            let to = 0.03 * (1 - Math.exp(-page.since / 0.3));
            if (page.connecting) to = 0.88 + 0.08 * (1 - Math.exp(-page.since / 0.9));
            else if (page.setupMs >= 0) { page.setUp += dt / page.eta; to = page.from + (0.86 - page.from) * page.along(page.setUp); }
            page.aim = Math.max(page.aim, to);
        }
    }
    readonly property string wait: {
        if (queued) return "Waiting for a free rig";
        if (connecting || setupMs <= 0) return "";
        const s = Math.ceil((1 - setUp) * eta / 5) * 5;
        return s > 5 ? "About " + s + " seconds" : "A few seconds";
    }

    // ---- The game comes in ----

    property bool drawn: false
    // Whether the page is still partly there, on top of the game.
    readonly property bool drawing: drawn && gone < 1
    property real gone: 0
    NumberAnimation { id: coming; target: page; property: "gone" }
    function draw() {
        if (drawn || App.reduced) return;
        drawn = true;
        aim = 1;
        coming.to = 1; coming.duration = 1000 * (1 - gone); coming.restart();
    }

    Spring { id: progress; to: page.aim; response: page.drawn ? 0.2 : 0.8; near: 0.00002 }
    readonly property real head: Theme.safeX + Math.max(bar.height, progress.value * bar.width)

    Under { id: shade; sourceItem: backdrop }
    StreamBackdrop { id: backdrop; anchors.fill: parent; visible: false; layer.enabled: true; layer.smooth: true; layer.mipmap: true; layer.textureSize: Theme.pixels(width, height) }
    ShaderEffect {
        anchors.fill: parent
        visible: !page.drawn || page.drawing
        fragmentShader: "qrc:/shaders/arrive.frag.qsb"
        readonly property real density: Theme.density
        readonly property size size: Qt.size(width, height)
        readonly property variant page: backdrop
        readonly property vector4d slot: Qt.vector4d(words.x + bar.x, words.y + bar.y, bar.width, bar.height)
        readonly property real end: parent.head
        readonly property real shown: words.there
        readonly property real go: page.gone
    }
    Keys.onPressed: e => film.steer(e)
    StreamAd { id: film; x: words.x; width: words.width; anchors.bottom: words.top; anchors.bottomMargin: Theme.group; under: shade; strength: words.there * words.away }
    Column {
        id: words
        x: Theme.safeX
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.safeY
        width: 900
        spacing: Theme.group
        // The words go first, so they never lie over the page's own or the game.
        readonly property real away: Math.max(0, 1 - page.gone * 7)
        property real there: App.player.phase === Player.None ? 0 : 1
        Behavior on there { NumberAnimation { duration: App.reduced ? 90 : 150; easing.type: Easing.OutQuad } }
        Words { width: parent.width; opacity: words.there * words.away; text: App.player.game.valid ? App.player.game.title : "Starting your game"; size: Theme.title; weight: Font.Bold; wrapMode: Text.WordWrap; maximumLineCount: 2; Accessible.role: Accessible.Heading }
        Item { id: bar; width: parent.width; height: 10; Accessible.role: Accessible.ProgressBar; Accessible.name: said.text }
        Item {
            width: parent.width
            height: said.height
            opacity: words.there * words.away
            // It stands on the left edge with the title, and the words follow it.
            Spinner { id: busy; size: 26; anchors.verticalCenter: said.verticalCenter }
            Swap { id: said; x: busy.width + 16; weight: Font.Medium; text: page.queued ? page.queue === 1 ? "You're next in the queue" : "Number " + page.queue.toLocaleString(Qt.locale(), "f", 0) + " in the queue" : page.message }
            // The time hangs from the end of the bar and is carried along by it.
            Words {
                id: time
                property string last
                x: hang.value
                text: page.wait || last
                onTextChanged: if (page.wait) last = page.wait
                color: Theme.secondary
                opacity: here.value
                transformOrigin: Item.Top
                rotation: App.reduced ? 0 : Math.max(-7, Math.min(7, (hang.value - hang.to) * 0.09))
                Spring { id: here; to: page.wait ? 1 : 0; response: 0.45 }
                Spring { id: hang; to: Math.min(bar.width - time.implicitWidth, Math.max(said.x + said.implicitWidth + 40, page.head - Theme.safeX - time.implicitWidth / 2)); response: 0.6; damping: 0.55; near: 0.05 }
            }
        }
        Item { width: 1; height: 8 - Theme.group }
        Action { id: cancel; under: shade; opacity: words.there * words.away; text: "Cancel"; onClicked: App.player.cancel() }
    }
}
