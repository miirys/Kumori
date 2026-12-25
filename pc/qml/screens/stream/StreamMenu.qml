import QtQuick
import QtQuick.Effects
import QtQuick.Window
import Kumori

// The in-game menu. The game goes on behind frosted glass; on the left what to do with it, on the
// right the stream's settings. A new picture is chosen first and applied with one press, so the
// stream reconnects once.
FocusScope {
    id: menu
    property Item source
    signal gone()
    readonly property var s: App.settings
    readonly property size playing: App.player.asked
    property int lines: 0
    property int fps: 0
    property int mbps: 0
    readonly property bool restaged: App.player.phase === Player.Live && (lines !== playing.width || fps !== playing.height)
    readonly property bool staged: restaged || App.player.phase === Player.Live && mbps !== App.player.bitrate
    readonly property string picked: Name.lines(lines) + " at " + fps + " fps"
    property bool shown: false
    // Stays as it was once the game is over, while the menu goes.
    readonly property string counted: App.player.playedFor
    property string played
    onCountedChanged: if (counted) played = counted

    function open() {
        lines = Name.standard(playing.width);
        fps = playing.height;
        mbps = App.player.bitrate;
        shown = true;
        Nav.push(menu);
        resume.forceActiveFocus(Qt.OtherFocusReason);
    }
    function close() {
        shown = false;
        typing.active = false;
        ending.active = false;
    }
    function askEnd() { ending.active = true; }
    Component.onDestruction: Nav.pop(menu)
    function leave() { App.player.menuOpen = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: left; open: menu.shown; onGone: menu.gone() }
    Swell { id: right; Timer { interval: 60; running: menu.shown; onTriggered: right.open = true } Connections { target: menu; function onShownChanged() { if (!menu.shown) right.open = false; } } }
    NumberAnimation on frost { id: arrive; running: false }
    property real frost: 0
    onShownChanged: { arrive.stop(); arrive.to = shown ? 1 : 0; arrive.duration = App.reduced ? 90 : 320; arrive.easing.type = Easing.OutQuad; arrive.start(); }

    // The moving picture, small and out of focus.
    Item {
        anchors.fill: parent
        opacity: menu.frost
        Loader {
            anchors.fill: parent
            active: App.rich
            sourceComponent: Item {
                ShaderEffectSource { id: small; sourceItem: menu.source; width: 480; height: 270; textureSize: Qt.size(480, 270); live: true; smooth: true; visible: false }
                MultiEffect {
                    source: small
                    width: 480
                    height: 270
                    transform: Scale { xScale: menu.width / 480; yScale: menu.height / 270 }
                    blurEnabled: true
                    blurMax: 32
                    blur: 1
                    saturation: 0.15
                    autoPaddingEnabled: false
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: App.rich ? "#75000000" : "#c8080808" }
                GradientStop { position: 1; color: App.rich ? "#b3000000" : "#e0080808" }
            }
        }
    }
    Shield { onOutside: menu.leave() }

    Item {
        anchors.centerIn: parent
        width: 600 + 80 + 1080
        height: Math.max(about.height, stream.height)

        Column {
            id: about
            width: 600
            anchors.verticalCenter: parent.verticalCenter
            opacity: Math.max(0.02, left.shown)
            scale: left.grow
            Item {
                width: 352
                height: 198
                RectangularShadow { anchors.fill: parent; radius: 20; blur: 48; offset.y: 12; color: "#73000000" }
                Rectangle { anchors.fill: parent; radius: 20; color: Theme.placeholder }
                Art { anchors.fill: parent; radius: 20; source: App.player.game.valid ? App.player.game.card : "" }
            }
            Words { width: parent.width; topPadding: 30; text: App.player.game.valid ? App.player.game.title : "Game"; size: Theme.title; weight: Font.Bold; wrapMode: Text.WordWrap; maximumLineCount: 2; Accessible.role: Accessible.Heading }
            Words { visible: text !== ""; topPadding: 8; text: menu.played ? "Playing for " + menu.played : ""; size: Theme.callout - 1; color: Theme.secondary }
            Item { width: 1; height: 28 }
            Rectangle {
                width: parent.width
                height: 140
                radius: 28
                color: "#17ffffff"
                Row {
                    y: 22
                    Fact { title: "Time Left"; value: App.player.timeLeft || "Unavailable"; note: App.model.unlimited ? "On your plan" : "This month"; low: App.player.timeLow }
                    Fact {
                        readonly property int minutes: Math.floor(Math.ceil(App.player.idleIn) / 60)
                        title: "Idle Timer"
                        value: App.player.idleIn < 0 ? "Off" : minutes >= 1 ? minutes + " min" : "Under a minute"
                        note: App.player.idleIn < 0 ? "Turn on in Settings" : "Without input"
                        low: App.player.idleLeft >= 0
                    }
                }
            }
            Item { width: 1; height: 40 }
            Column {
                width: parent.width
                spacing: 14
                Action { id: resume; width: parent.width; height: 80; centred: false; text: "Resume"; icon: "play"; onClicked: menu.leave() }
                Action { width: parent.width; height: 80; centred: false; text: "Leave Game Running"; icon: "sign-out"; onClicked: App.player.leave() }
                Action { id: end; width: parent.width; height: 80; centred: false; text: "End Game"; icon: "power"; danger: true; onClicked: menu.askEnd() }
            }
        }

        Column {
            id: stream
            x: 680 + 48
            width: 1080 - 96
            anchors.verticalCenter: parent.verticalCenter
            spacing: 34
            opacity: Math.max(0.02, right.shown)
            scale: right.grow
            Lot {
                title: "Resolution"
                Chips {
                    options: [2160, 1440, 1080, 720].map(n => ({ value: n, text: Name.lines(n), can: App.player.modeAllowed(n, menu.fps) || App.player.modeAllowed(n, 60) }))
                    value: menu.lines
                    onPicked: v => { menu.lines = v; if (!App.player.modeAllowed(v, menu.fps)) menu.fps = 60; }
                }
            }
            Lot {
                title: "Frame Rate"
                Chips {
                    options: [60, 120, 240].map(n => ({ value: n, text: n + " fps", can: App.player.modeAllowed(menu.lines, n) }))
                    value: menu.fps
                    onPicked: v => menu.fps = v
                }
            }
            Lot {
                title: "Bitrate"
                note: Name.bitrate(menu.mbps)
                Row {
                    spacing: 14
                    Slide {
                        width: 984 - 14 - auto.width
                        label: "Bitrate, " + Name.bitrate(menu.mbps)
                        from: 10; to: 100; step: 5
                        value: menu.mbps || 50
                        idle: menu.mbps === 0
                        onMoved: v => menu.mbps = v
                    }
                    Action { id: auto; width: (984 - 14 * 3) / 4; height: 76; text: "Automatic"; selected: menu.mbps === 0; onClicked: menu.mbps = 0 }
                }
            }
            Item {
                width: parent.width
                height: 76
                Words { visible: !menu.staged; anchors.verticalCenter: parent.verticalCenter; text: "Streaming in " + menu.picked; size: Theme.detail; color: Theme.tertiary }
                Action { visible: menu.staged; width: parent.width; height: 76; selected: true; text: menu.restaged ? "Switch to " + menu.picked : menu.mbps ? "Allow up to " + menu.mbps + " Mbps" : "Use the automatic bitrate"; icon: "arrows-clockwise"; onClicked: App.player.changeStream(menu.lines, menu.fps, menu.mbps) }
            }
            Lot {
                title: "Options"
                Grid {
                    columns: 3
                    spacing: 16
                    Tile { icon: "gauge"; title: "Stats"; value: Name.stats[menu.s.stats] ?? "Off"; onClicked: menu.s.cycleStats() }
                    Tile { icon: App.player.muted ? "speaker-slash" : "speaker-high"; title: "Sound"; value: App.player.muted ? "Off" : "On"; onClicked: App.player.muted = !App.player.muted }
                    Tile { id: type; icon: "keyboard"; title: "Type in the Game"; onClicked: typing.active = true }
                    Tile {
                        icon: "lightning"
                        title: "NVIDIA Reflex"
                        value: menu.playing.height < 120 ? "At 120 fps and up" : menu.s.reflex === App.player.reflex ? (menu.s.reflex ? "On" : "Off") : menu.s.reflex ? "On from the next launch" : "Off from the next launch"
                        onClicked: menu.s.reflex = !menu.s.reflex
                    }
                    Tile { icon: "television"; title: "Refresh Picture"; onClicked: { App.player.refreshPicture(); menu.leave(); } }
                    Tile { icon: "frame-corners"; title: "Full Screen"; value: menu.Window.window?.full ? "On" : "Off"; onClicked: menu.Window.window.toggleFull() }
                }
            }
        }
    }

    Loader { id: typing; anchors.fill: parent; active: false; sourceComponent: StreamTyping { onClosed: typing.active = false } }
    Loader {
        id: ending
        anchors.fill: parent
        active: false
        sourceComponent: EndDialog { game: App.player.game.valid ? App.player.game.title : "this game"; onAgreed: App.player.quit(); onClosed: ending.active = false }
    }

    component Lot: Column {
        id: lot
        property string title
        property string note
        spacing: 16
        width: parent.width
        Row {
            spacing: 14
            Words { text: lot.title; size: Theme.detail; weight: Font.DemiBold; color: Theme.tertiary; Accessible.role: Accessible.Heading }
            Words { visible: text !== ""; text: lot.note; size: Theme.detail; color: Theme.secondary; font.features: ({ "tnum": 1 }) }
        }
    }
    component Chips: Row {
        id: chips
        property var options
        property int value
        signal picked(int v)
        spacing: 14
        Repeater {
            model: chips.options.length
            Action {
                required property int index
                readonly property var option: chips.options[index]
                width: (984 - 14 * 3) / 4
                height: 76
                text: option.text
                enabled: option.can
                selected: option.value === chips.value
                landing: selected
                onClicked: chips.picked(option.value)
            }
        }
    }
    component Fact: Item {
        id: fact
        property string title
        property string value
        property string note
        property bool low: false
        width: 300
        height: 96
        Column {
            x: 28
            width: parent.width - 40
            spacing: 5
            Words { text: fact.title; size: Theme.detail; weight: Font.DemiBold; color: Theme.tertiary }
            Words { width: parent.width; text: fact.value; size: Theme.callout; weight: Font.DemiBold; color: fact.low ? "#ffc74d" : Theme.primary; font.features: ({ "tnum": 1 }) }
            Words { width: parent.width; text: fact.note; size: Theme.detail; color: Theme.secondary }
        }
    }
    component Tile: Press {
        id: tile
        property string icon
        property string title
        property string value
        readonly property color ink: Theme.mix(Theme.primary, Theme.ink, platter.amount)
        label: title + (value ? ", " + value : "")
        width: (984 - 32) / 3
        height: 140
        z: lit ? 1 : 0
        scale: App.reduced ? 1 : 1 + 0.03 * lift.value - 0.03 * push.value
        Spring { id: lift; to: tile.lit ? 1 : 0; response: 0.44; damping: 0.84 }
        Spring { id: push; to: tile.pressed && tile.lit ? 1 : 0; response: 0.2; damping: 1 }
        Rectangle { anchors.fill: parent; radius: Theme.buttonRadius; color: "#1fffffff" }
        Platter { id: platter; on: tile.lit }
        Icon { x: 26; y: 20; name: tile.icon; size: 34; color: tile.ink }
        Column {
            x: 26
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 18
            Words { text: tile.title; size: Theme.callout - 2; weight: Font.DemiBold; color: tile.ink }
            Words { visible: text !== ""; text: tile.value; size: Theme.detail; color: tile.ink; opacity: 0.62 }
        }
    }
}
