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
    // The game was agreed on in HDR. That stays until its last picture is gone.
    property bool hdr: false
    Connections { target: App.player; function onLinkChanged() { if (App.player.hdr) show.hdr = true; } }
    // The picture itself is moving or fading, so all of the window is brought into HDR as one.
    readonly property bool mixed: hdr && visible && (opacity < 1 || showcase.up || showcase.changing)
    // Otherwise only what lies over it is, and the picture goes straight to the screen.
    readonly property bool pages: idling.visible || note.visible || waitingPage.visible || endedPage.visible || pointer.up || (menu.item?.visible ?? false)
    readonly property bool laid: hdr && !mixed && (pages || stats.up)
    readonly property rect part: laid && !pages && stats.room.width > 0 ? whole(stats.room) : Qt.rect(0, 0, 0, 0)
    // On whole pixels.
    function whole(r) {
        const d = Theme.density, x = Math.floor(r.x * d), y = Math.floor(r.y * d);
        return Qt.rect(x / d, y / d, Math.ceil(r.width * d) / d, Math.ceil(r.height * d) / d);
    }
    signal fullscreen()
    signal steered(var e)

    opacity: 0
    visible: opacity > 0
    states: State { name: "on"; when: show.on || show.held; PropertyChanges { show.opacity: 1 } }
    transitions: [
        Transition { to: "on"; NumberAnimation { property: "opacity"; duration: App.reduced ? 90 : 280; easing.type: Easing.InOutQuad } },
        // First what was drawn over the game goes, then the game's last picture gives way to the page, the
        // way it came.
        Transition { from: "on"; SequentialAnimation { PauseAnimation { duration: App.reduced ? 0 : 130 } NumberAnimation { property: "opacity"; duration: App.reduced ? 90 : 680; easing.type: Easing.InOutQuad } } }
    ]
    onOpacityChanged: { covers = on && opacity >= 1; if (opacity === 0 && !on) { face = Player.None; menu.active = false; hdr = false; } }
    // It fades as one picture. Piece by piece, each would show what lies behind it.
    layer.enabled: opacity > 0 && opacity < 1
    layer.textureSize: Qt.size(Math.max(1, Math.ceil(width * Theme.ratio)), Math.max(1, Math.ceil(height * Theme.ratio)))
    layer.format: hdr ? ShaderEffectSource.RGBA16F : ShaderEffectSource.RGBA8
    layer.smooth: true
    layer.mipmap: !on
    layer.samplerName: "page"
    layer.effect: ShaderEffect {
        fragmentShader: "qrc:/shaders/part.frag.qsb"
        readonly property size size: Qt.size(width / Theme.unit, height / Theme.unit)
        readonly property real density: Theme.density
        readonly property real go: show.on || App.reduced ? -1 : 1 - show.opacity
    }

    onOnChanged: {
        // The last game's menu may still be on its way out, and the picture may not have begun to go.
        if (on) { menu.active = false; rehearsal.step = Math.min(rehearsal.step, 3); covers = opacity >= 1; Nav.push(keys); take(); }
        else { covers = false; Nav.popFrom(keys); }
    }
    onLiveChanged: if (live) { video.warm(); take(); }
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

    Item {
        id: scene
        anchors.fill: parent
        Rectangle { anchors.fill: parent; color: "black"; visible: !showcase.still }
        Showcase {
            id: showcase
            anchors.fill: parent
            on: show.live && (menu.item?.stoodBack ?? false)
            warm: rehearsal.active && rehearsal.step === 3
            scene: scene
            cover: cover
            // A pretend stream has no picture, only the shape it would have.
            full: App.demo ? fitted : video.picture.width > 0 ? video.picture : Qt.rect(0, 0, width, height)
            readonly property rect fitted: {
                const a = App.player.stats, k = Math.min(width / Math.max(1, a.width), height / Math.max(1, a.height));
                return a.width > 0 ? Qt.rect((width - a.width * k) / 2, (height - a.height * k) / 2, a.width * k, a.height * k) : Qt.rect(0, 0, width, height);
            }
            Binding on edge { when: !!menu.item; value: menu.item?.home ?? 0; restoreMode: Binding.RestoreNone }
        }
        // What holds the picture is moved and scaled, never the picture itself, which would fit
        // itself anew for every frame.
        Item {
            id: screen
            width: parent.width
            height: parent.height
            // As the page before it goes past, the game behind it comes to rest from a hair larger.
            readonly property real near: show.live && waitingPage.item?.drawing ? 1 + 0.04 * Math.pow(1 - waitingPage.item.gone, 3) : 1
            transform: [
                Scale { origin.x: screen.width / 2; origin.y: screen.height / 2; xScale: screen.near; yScale: screen.near },
                Scale { xScale: showcase.scaleX; yScale: showcase.scaleY },
                Translate { x: showcase.now.x - showcase.full.x * showcase.scaleX; y: showcase.now.y - showcase.full.y * showcase.scaleY }
            ]
            StreamPicture {
                id: video
                anchors.fill: parent
                player: App.player
                fine: App.settings.upscaling === "enhanced"
                close: App.rich
                filters: App.filters
                corner: showcase.corner / showcase.scaleX
                hdr: show.hdr
                onPictureChanged: App.placePicture(scene, video.picture, video.streamSize) // as it is without the menu
            }
            Loader {
                x: showcase.full.x; y: showcase.full.y
                width: showcase.full.width; height: showcase.full.height
                clip: true
                active: App.demo && show.face === Player.Live
                sourceComponent: Image { source: App.player.game.hero; fillMode: Image.PreserveAspectCrop; sourceSize.width: 1920 }
            }
            // Its corners are covered, which costs less than cutting them.
            Repeater {
                model: App.demo && showcase.up ? 4 : 0
                Item {
                    id: nook
                    required property int index
                    readonly property real r: video.corner
                    x: showcase.full.x + (index % 2 ? showcase.full.width - r : 0)
                    y: showcase.full.y + (index > 1 ? showcase.full.height - r : 0)
                    width: r; height: r
                    clip: true
                    Rectangle {
                        x: nook.index % 2 ? -3.5 * nook.r : -0.5 * nook.r
                        y: nook.index > 1 ? -3.5 * nook.r : -0.5 * nook.r
                        width: 5 * nook.r; height: 5 * nook.r
                        radius: 1.5 * nook.r
                        color: "transparent"
                        border { width: 0.5 * nook.r; color: "#060506" }
                    }
                }
            }
        }
    }

    Item { id: cover; anchors.fill: parent }

    MouseArea { anchors.fill: parent; z: 10; visible: !show.on; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: w => w.accepted = true }

    // Presses that were not the game's, whatever is on top.
    Item {
        id: keys
        width: Theme.w
        height: Theme.h
        scale: Theme.unit
        transformOrigin: Item.TopLeft
        layer.enabled: show.laid
        layer.sourceRect: show.part
        layer.textureSize: { const p = show.part.width > 0 ? show.part : keys; return Qt.size(Math.max(1, Math.round(p.width * Theme.density)), Math.max(1, Math.round(p.height * Theme.density))); }
        layer.effect: HdrLayer { part: show.part }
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

        // What will lie over the game is drawn while the game is still on its way, too faint to see,
        // so that its first time holds up no picture. A step at a time, once the page stands still.
        Timer {
            interval: 260
            repeat: true
            running: show.waiting && show.covers && rehearsal.step < 6
            onTriggered: {
                if (menu.status === Loader.Loading) return;
                switch (++rehearsal.step) {
                case 2: video.warm(); break;
                case 4: menu.asynchronous = menu.active = true; break;
                }
            }
        }
        Loader {
            id: rehearsal
            property int step: 0
            active: show.waiting && step > 0 && step < 4
            opacity: 0.002
            sourceComponent: Item {
                Behind { id: behind; page: scene; area: Qt.rect(0, 0, 64, 64) }
                InStep { of: behind }
                Glass { width: 64; height: 64; under: behind.clear; over: behind.frost; liquid: true }
            }
        }

        Fade { id: waitingPage; anchors.fill: parent; on: show.face === Player.Starting || show.face === Player.Queued || show.face === Player.Connecting; held: show.live && (item?.drawing ?? false); sourceComponent: StreamWaiting { } }
        Fade { id: endedPage; anchors.fill: parent; on: show.face === Player.Ended; sourceComponent: StreamEnded { } }

        // ---- Over the game ----
        Item {
            id: over
            anchors.fill: parent
            visible: show.live
            readonly property bool clear: show.live && !App.player.menuOpen
            GamePointer { id: pointer; visible: up && !(menu.item?.visible ?? false) }
            StreamStats { id: stats; source: scene; shown: over.clear || show.live && (menu.item?.previews ?? false); indent: menu.item ? Math.max(0, menu.item.covered) : 0 }
            Rise {
                id: idling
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
            enabled: false // on its way out it takes no presses: the session may be someone else's by now
            opacity: show.on ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: App.reduced ? 90 : 170; easing.type: Easing.OutQuad } }
            layer.enabled: opacity < 1 && opacity > 0
            layer.textureSize: Theme.pixels(width, height)
            onOnChanged: {
                enabled = on; // before anything in it is given the keys
                if (on) { asynchronous = false; active = true; item.open(); } else Qt.callLater(shut);
            }
            // Left alone when the game is over with it: the menu goes with everything else.
            function shut() { if (item && !on && show.on) { item.close(); show.take(); } }
            sourceComponent: StreamMenu { source: scene; ground: showcase; display: showcase.place; stood: showcase.share; clear: showcase.still; ahead: show.waiting && rehearsal.step === 5; onGone: show.take() }
        }
    }
}
