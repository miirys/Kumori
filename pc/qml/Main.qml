import QtQuick
import QtQuick.Window
import Kumori

Window {
    id: window
    title: App.player.active && App.player.game.valid ? App.player.game.title : "Kumori"
    readonly property var asked: App.windowed.split("x").map(Number)
    width: asked.length === 2 ? asked[0] : Math.min(1600, Math.round(Screen.desktopAvailableWidth * 0.8))
    height: asked.length === 2 ? asked[1] : Math.min(900, Math.round(Screen.desktopAvailableHeight * 0.8))
    minimumWidth: 960
    minimumHeight: 540
    color: "#080808"
    visible: true
    readonly property bool full: visibility === Window.FullScreen

    // A desk's stage is as many points across or down at every size, so a page is the same picture in any
    // window: a wider one has more tiles in a row and a taller one more rows. Below what 1280 by 720 has,
    // points stop shrinking and there are fewer of them, or the words could not be read.
    readonly property real fit: Math.min(width / 1920, height / 1080)
    readonly property real unit: App.couch ? Math.max(0.5, fit) : Math.max(0.7 * 2 / 3, 0.7 * fit)
    Binding { target: Theme; property: "couch"; value: App.couch }
    Binding { target: Theme; property: "unit"; value: window.unit }
    Binding { target: Theme; property: "ratio"; value: window.Screen.devicePixelRatio }
    Binding { target: Theme; property: "w"; value: window.width / window.unit }
    Binding { target: Theme; property: "h"; value: window.height / window.unit }

    // Arrows nothing on the way up wanted: go to whatever is nearest.
    function steer(e) {
        if (e.key === Qt.Key_Left || e.key === Qt.Key_Right || e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
            e.accepted = true;
            App.move(Nav.scope, e.key);
        } else if (e.key === Qt.Key_F11) {
            e.accepted = true;
            toggleFull();
        } else if (Nav.scope && Nav.scope.shoulder) Nav.scope.shoulder(e); // nothing has the focus yet
    }
    function toggleFull() { visibility = full ? (wasMaximized ? Window.Maximized : Window.Windowed) : Window.FullScreen; }
    property bool wasMaximized: false
    onVisibilityChanged: v => { if (v === Window.Maximized) wasMaximized = true; else if (v === Window.Windowed) wasMaximized = false; }

    // Full screen for a game, and back to how the window was after it.
    property bool wentFull: false
    readonly property bool playing: App.player.active
    onPlayingChanged: {
        if (playing) opening.active = false;
        if (playing && App.settings.fullscreen && !full && App.windowed === "") { wentFull = true; toggleFull(); }
        else if (!playing && wentFull) {
            wentFull = false;
            if (full) { stream.held = true; settled.restart(); toggleFull(); }
        }
    }
    // The window goes back to its size behind the last picture, which then gives way to the page.
    Timer { id: settled; interval: 180; onTriggered: stream.held = false }
    // The first press asks, over a running game. The next one means it.
    property bool warned: false
    onClosing: e => {
        if (stream.live && !warned) { e.accepted = false; warned = true; stream.askEnd(); return; }
        e.accepted = App.leaving();
        if (e.accepted) Qt.exit(0);
    }
    Connections { target: App.player; function onMenuChanged() { if (!App.player.menuOpen) window.warned = false; } }

    // Only while a game in HDR comes, goes or stands back is all of it drawn as one, with room for
    // light brighter than white.
    Rectangle {
        id: whole
        anchors.fill: parent
        color: layer.enabled ? window.color : "transparent"
        layer.enabled: stream.mixed
        layer.format: ShaderEffectSource.RGBA16F
        layer.textureSize: Qt.size(Math.ceil(width * Theme.ratio), Math.ceil(height * Theme.ratio))
        layer.effect: HdrLayer { }

        StreamLayer { id: stream; anchors.fill: parent; z: 2; onSteered: e => window.steer(e); onFullscreen: { window.wentFull = false; window.toggleFull(); } }

        Item {
            id: stage
            visible: !stream.covers // nothing under a game draws or moves
            width: Theme.w
            height: Theme.h
            scale: window.unit
            transformOrigin: Item.TopLeft
            focus: true
            Component.onCompleted: Nav.scopeRoot = stage

            Keys.onPressed: e => window.steer(e)

            // The page is made under the opening, in small pieces and as early as it can be, and is there
            // when the cloud parts.
            Loader {
                id: main
                Component.onCompleted: { Nav.page = main; turn(); }
                anchors.fill: parent
                readonly property string what: App.model.signedIn ? "browse" : App.model.starting ? "" : "signin"
                property string now
                asynchronous: opening.active
                enabled: !opening.active || opening.item.leaving
                opacity: !opening.active || opening.over || opening.item.drawn ? 1 : 0
                sourceComponent: now === "browse" ? browse : now === "signin" ? signIn : null
                onWhatChanged: turn()
                function turn() {
                    if (opening.active && !opening.over) now = what;
                    else if (App.model.starting) opening.active = opening.over = true; // signed in just now
                    else change.restart();
                }
                function first() {
                    if (Nav.scope !== item) return; // a page over it has the keys
                    if (item.page) item.page.first();
                    else if (item.first) item.first();
                }
                SequentialAnimation {
                    id: change
                    NumberAnimation { target: main; property: "opacity"; to: 0; duration: App.reduced ? 45 : 110 }
                    ScriptAction { script: main.now = main.what }
                    NumberAnimation { target: main; property: "opacity"; to: 1; duration: App.reduced ? 45 : 200 }
                }
            }
            // Nothing on this thread moves under the opening, so it can make pages all the time.
            Timer { interval: 3; repeat: true; running: opening.active && !!opening.item && !opening.item.leaving; onTriggered: App.make(12) }
            Component { id: browse; Browse {} }
            Component { id: signIn; SignIn {} }
            Loader {
                id: opening
                property bool over: false
                anchors.fill: parent
                z: 110
                active: true
                Binding { target: Nav; property: "opening"; value: opening.active }
                sourceComponent: Splash {
                    over: opening.over
                    made: main.status === Loader.Ready && !opening.over
                    done: !App.model.starting
                    onClosed: if (opening.over) { main.now = main.what; opening.over = false; }
                    onParting: if (main.item.mark && !plain) { goal = main.item.mark(); main.item.marked = false; }
                    onLeavingChanged: main.first()
                    onGone: { if (main.item.marked === false) main.item.marked = true; opening.active = false; }
                }
            }

            // "End this game?", over whatever asked.
            Loader {
                id: ending
                property string game
                property var then
                anchors.fill: parent
                active: false
                z: 100
                sourceComponent: EndDialog { game: ending.game; onAgreed: { const f = ending.then; ending.then = null; if (f) f(); } onClosed: ending.active = false }
            }
            Connections {
                target: Nav
                function onAsk(game, then) { ending.game = game; ending.then = then; ending.active = true; }
            }
        }
    }
}
