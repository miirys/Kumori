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

    // The stage never has fewer points than a television. A window at a desk is read from closer
    // than one, so there it shows more rather than larger.
    readonly property real fit: Math.min(width / 1920, height / 1080)
    readonly property real unit: Math.max(0.5, full ? fit : Math.min(fit, 0.8))
    Binding { target: Theme; property: "unit"; value: window.unit }
    Binding { target: Theme; property: "ratio"; value: window.Screen.devicePixelRatio }
    Binding { target: Theme; property: "w"; value: window.width / window.unit }
    Binding { target: Theme; property: "h"; value: window.height / window.unit }

    function toggleFull() { visibility = full ? (wasMaximized ? Window.Maximized : Window.Windowed) : Window.FullScreen; }
    property bool wasMaximized: false
    onVisibilityChanged: v => { if (v === Window.Maximized) wasMaximized = true; else if (v === Window.Windowed) wasMaximized = false; }

    Item {
        id: stage
        width: Theme.w
        height: Theme.h
        scale: window.unit
        transformOrigin: Item.TopLeft
        focus: true
        Component.onCompleted: Nav.scopeRoot = stage

        // Arrows nothing on the way up wanted: go to whatever is nearest.
        Keys.onPressed: e => {
            if (e.key === Qt.Key_Left || e.key === Qt.Key_Right || e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                e.accepted = true;
                App.move(Nav.scope, e.key);
            } else if (e.key === Qt.Key_F11) {
                e.accepted = true;
                window.toggleFull();
            }
        }

        Loader {
            id: main
            anchors.fill: parent
            readonly property string what: App.model.starting ? "splash" : App.model.signedIn ? "browse" : "signin"
            property string now: what
            onWhatChanged: change.restart()
            sourceComponent: now === "splash" ? splash : now === "browse" ? browse : signIn
            SequentialAnimation {
                id: change
                NumberAnimation { target: main; property: "opacity"; to: 0; duration: App.reduced ? 45 : 110 }
                ScriptAction { script: main.now = main.what }
                NumberAnimation { target: main; property: "opacity"; to: 1; duration: App.reduced ? 45 : 200 }
            }
        }
        Component { id: splash; Item { Image { anchors.centerIn: parent; source: "qrc:/assets/kumori-wordmark.svg"; sourceSize.width: 1260; width: 420; fillMode: Image.PreserveAspectFit; Accessible.name: "Kumori" } } }
        Component { id: browse; Browse {} }
        Component { id: signIn; SignIn {} }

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
