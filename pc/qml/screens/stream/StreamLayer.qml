import QtQuick
import QtQuick.Effects
import Kumori

// The stream above everything else: the picture, and what Kumori draws over it. The picture is
// laid out in the window's own pixels, everything else on the stage.
Item {
    id: show
    readonly property int phase: App.player.phase
    readonly property bool on: phase !== Player.None
    readonly property bool live: phase === Player.Live
    readonly property bool waiting: phase === Player.Starting || phase === Player.Queued || phase === Player.Connecting
    // Up and still, so nothing under it needs drawing.
    property bool covers: false
    // What is on screen, which stays there while all of it dissolves into the page underneath.
    property int face: Player.None
    onPhaseChanged: if (phase !== Player.None) face = phase
    // The window is changing size: the picture stays up until it has.
    property bool held: false
    signal fullscreen()
    signal steered(var e)

    opacity: 0
    visible: opacity > 0
    states: State { name: "on"; when: show.on || show.held; PropertyChanges { show.opacity: 1 } }
    transitions: [
        Transition { to: "on"; NumberAnimation { property: "opacity"; duration: App.reduced ? 90 : 280; easing.type: Easing.InOutQuad } },
        // First what was drawn over the game goes, then the game's last picture gives way to the page.
        Transition { from: "on"; SequentialAnimation { PauseAnimation { duration: App.reduced ? 0 : 130 } NumberAnimation { property: "opacity"; duration: App.reduced ? 90 : 460; easing.type: Easing.InOutSine } } }
    ]
    onOpacityChanged: { covers = on && opacity >= 1; if (opacity === 0 && !on) { face = Player.None; menu.active = false; } }
    // It fades as one picture. Piece by piece, each would show what lies behind it.
    layer.enabled: opacity > 0 && opacity < 1
    layer.textureSize: Qt.size(Math.max(1, Math.ceil(width * Theme.ratio)), Math.max(1, Math.ceil(height * Theme.ratio)))

    onOnChanged: {
        if (on) { Nav.push(keys); take(); }
        else { covers = false; Nav.popFrom(keys); }
    }
    onLiveChanged: if (live) take()
    function take() { if (!menu.on && live) keys.forceActiveFocus(Qt.OtherFocusReason); }

    function shortcut(action) {
        switch (action) {
        case 0: App.player.menuOpen = !App.player.menuOpen; break;
        case 1: App.settings.cycleStats(); break;
        case 2: show.fullscreen(); break;
        case 5: askEnd(); break;
        }
    }
    function askEnd() {
        if (!live) return;
        App.player.menuOpen = true;
        if (menu.item) menu.item.askEnd();
    }
    Connections { target: App; enabled: show.on; function onShortcut(action) { show.shortcut(action); } }

    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: w => w.accepted = true }

    Rectangle { anchors.fill: parent; color: "black" }
    Item {
        id: screen
        anchors.fill: parent
        StreamPicture {
            id: video
            anchors.fill: parent
            player: App.player
            onPictureChanged: App.placePicture(video, video.picture, video.streamSize)
        }
        Loader {
            anchors.fill: parent
            active: App.demo && show.face === Player.Live
            sourceComponent: Image { source: App.player.game.hero; fillMode: Image.PreserveAspectCrop; sourceSize.width: 1920 }
        }
    }

    MouseArea { anchors.fill: parent; z: 10; visible: !show.on; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: w => w.accepted = true }

    // Presses that were not the game's, whatever is on top.
    Item {
        id: keys
        width: Theme.w
        height: Theme.h
        scale: Theme.unit
        transformOrigin: Item.TopLeft
        Keys.onPressed: e => {
            const action = App.shortcuts.which(e.nativeScanCode, e.key, e.modifiers);
            if (action >= 0 && action !== 4) {
                e.accepted = true;
                if (!e.isAutoRepeat && (show.live || action === 2)) show.shortcut(action);
            } else if (show.live && !App.player.menuOpen) {
                e.accepted = true;
            } else {
                show.steered(e);
            }
        }

        Fade { anchors.fill: parent; on: show.face === Player.Starting || show.face === Player.Queued || show.face === Player.Connecting; sourceComponent: StreamWaiting { } }
        Fade { anchors.fill: parent; on: show.face === Player.Ended; sourceComponent: StreamEnded { } }

        // ---- Over the game ----
        Item {
            id: over
            anchors.fill: parent
            visible: show.live
            readonly property bool clear: show.live && !App.player.menuOpen
            StreamStats { shown: over.clear }
            Rise {
                on: over.clear && App.player.idleLeft >= 0
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height - height - 40
                width: idle.width
                height: idle.height
                IdleWarning { id: idle }
            }
            Rise {
                id: note
                on: false
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height - height - 40
                width: noted.width
                height: noted.height
                Glass {
                    id: noted
                    property alias text: words.text
                    tint: 0.86
                    radius: 28
                    width: words.width + 56
                    height: words.height + 36
                    Words { id: words; anchors.centerIn: parent; width: Math.min(implicitWidth, 1050); size: 29; weight: Font.Medium; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; Accessible.role: Accessible.AlertMessage }
                }
            }
            Timer { id: noteOver; interval: 8000; onTriggered: note.on = false }
            Connections {
                target: App.player
                function onNotice(text) { noted.text = text; note.on = over.clear && App.player.idleLeft < 0; noteOver.restart(); }
                function onMenuChanged() { if (App.player.menuOpen) note.on = false; }
                function onPhaseChanged() { if (!show.live) note.on = false; }
            }
        }

        Loader {
            id: menu
            readonly property bool on: show.live && App.player.menuOpen
            anchors.fill: parent
            active: false
            opacity: show.on ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: App.reduced ? 90 : 170; easing.type: Easing.OutQuad } }
            layer.enabled: opacity < 1 && opacity > 0
            layer.textureSize: Theme.pixels(width, height)
            onOnChanged: if (on) { active = true; item.open(); } else Qt.callLater(shut)
            // Left alone when the game is over with it: the menu goes with everything else.
            function shut() { if (item && !on && show.on) item.close(); }
            sourceComponent: StreamMenu { source: screen; onGone: { menu.active = false; show.take(); } }
        }
    }
}
