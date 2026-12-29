import QtQuick
import QtQuick.Window
import Kumori

// The in-game menu, down the left with the game going on beside it: a bar with its pages, the open
// page, only as tall as what is on it, and the ways out. They are one body of glass, and each runs
// out of the one above it like a drop. What can change under way does so at once. A new picture
// is chosen first and applied with one press, so the stream reconnects once.
FocusScope {
    id: menu
    property Item source
    // While the stream stands back from the menu: what the menu lies on then, where the picture
    // stands in the window, and how far it is on its way there.
    property Item ground
    property rect display
    property real stood: 0
    property bool clear: false
    // Made while the game is still on its way and kept for as long as it is on, so that opening it
    // takes no time. `ahead` has it drawn once where it waits, beside the window.
    property bool ahead: false
    visible: shown || slide.moving || ahead
    signal gone()
    readonly property var s: App.settings
    readonly property size playing: App.player.asked
    property int lines: 0
    property int fps: 0
    property int mbps: 0
    readonly property bool restaged: App.player.phase === Player.Live && (lines !== playing.width || fps !== playing.height)
    readonly property bool waits: staged && at === 1 // chosen, and shown where it was
    readonly property bool staged: restaged || App.player.phase === Player.Live && mbps !== App.player.bitrate
    readonly property string picked: Name.lines(lines) + " at " + fps + " fps"
    property bool shown: false
    // Stays as it was once the game is over, while the menu goes.
    readonly property string counted: App.player.playedFor
    property string played
    onCountedChanged: if (counted) played = counted

    readonly property var pages: [
        { title: "Game", icon: "play-circle", body: game },
        { title: "Stream", icon: "monitor-play", body: stream },
        { title: "Sound", icon: "speaker-high", body: sound },
        { title: "Stats", icon: "chart-bar", body: numbers },
        { title: "Controls", icon: "game-controller", body: controls },
        { title: "Overlay", icon: "stack-simple", body: overlay }
    ]
    property int at: 0
    readonly property real wide: 520
    readonly property real apart: 12
    readonly property real corner: 44
    readonly property bool stoodBack: shown && at === 5 // the picture is seen whole as it is changed
    readonly property real home: 28 + wide
    readonly property bool previews: shown && at === 3 // the stats are seen as they are chosen
    readonly property real edge: panel.x + panel.width // how far it reaches in over the game
    readonly property real covered: edge + (choice.item?.spread ?? 0) // and with its choices open
    readonly property var rates: [0, 15, 20, 30, 40, 50, 60, 75, 85, 100] // Mbps, 0 is automatic

    function open() {
        lines = playing.width; // 1600 on an ultrawide display that asked for 4K
        fps = playing.height;
        mbps = App.player.bitrate;
        const asked = App.startPage.split("/").slice(1);
        // Opened again while it is still going, it comes back with the page it had.
        if (slide.value < 0.02) at = Math.max(0, ["game", "stream", "sound", "stats", "controls", "overlay"].findIndex(n => asked.includes(n)));
        shown = true;
        Nav.push(menu);
        enter();
    }
    function close() {
        shown = false;
        typing.active = false;
        ending.active = false;
        erasing.active = false;
        if (choice.item) choice.item.leave();
    }
    function enter() { const p = leaves.itemAt(at); if (p && p.item) App.enter(p.item); }
    function turnTo(i) { at = i; }
    function choose(title, options, read, write) {
        const row = Window.window.activeFocusItem;
        if (!row) return;
        if (choice.item && !choice.item.done) return;
        if (choice.item && choice.ask.row === row) { choice.item.come(); return; } // still on its way out
        choice.active = false;
        choice.ask = { row: row, options: options, read: read, write: write };
        choice.active = true;
    }
    // What a stream of this height was asked for as. An ultrawide display makes 1600 lines of 4K.
    function preset(n) { return n > 1440 ? 2160 : Name.standard(n); }
    function apply() { App.player.changeStream(restaged ? preset(lines) : lines, fps, mbps); }
    function askEnd() { ending.active = true; }
    Component.onDestruction: Nav.pop(menu)
    function leave() { App.player.menuOpen = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()
    // A controller's shoulder buttons go to the page beside, from wherever the focus is.
    Keys.onPressed: e => shoulder(e)
    function shoulder(e) {
        const by = e.key === Qt.Key_PageUp ? -1 : e.key === Qt.Key_PageDown ? 1 : 0;
        if (!by || !App.pad || Nav.scope !== menu) return;
        e.accepted = true;
        const i = at + by;
        if (e.isAutoRepeat || i < 0 || i >= pages.length) return;
        const bar = tabs.itemAt(at).activeFocus;
        turnTo(i);
        const page = leaves.itemAt(i).item;
        if (bar || !page || !App.enter(page)) tabs.itemAt(i).forceActiveFocus(Qt.OtherFocusReason);
    }

    Spring { id: slide; to: menu.shown ? 1 : 0; response: App.reduced ? 0.09 : menu.shown ? 0.38 : 0.3; damping: menu.shown ? 0.92 : 1; onMovingChanged: if (!moving && !menu.shown) { Nav.pop(menu); menu.at = 0; menu.gone(); } }
    Component.onCompleted: slide.snap(0)

    Behind { id: beside; page: menu.clear ? menu.ground : menu.source; area: Qt.rect(0, 0, 56 + menu.wide, Theme.h) }
    // What is asked over the menu may lie anywhere.
    readonly property alias behind: behind
    Behind { id: behind; page: typing.active || ending.active || erasing.active ? menu.source : null }
    InStep { of: beside }
    InStep { of: behind }
    Shield { onOutside: menu.leave() }
    // Pressed, the picture shows itself as it came.
    MouseArea {
        id: glimpse
        x: menu.display.x / Theme.unit; y: menu.display.y / Theme.unit
        width: menu.display.width / Theme.unit; height: menu.display.height / Theme.unit
        enabled: menu.clear && menu.stoodBack
        onPressedChanged: App.filters.bare = pressed
    }
    Words {
        x: glimpse.x + (glimpse.width - width) / 2
        y: glimpse.y + glimpse.height + 22
        text: "Original"
        size: Theme.detail
        weight: Font.DemiBold
        color: Theme.secondary
        visible: opacity > 0.004
        opacity: App.filters.bare && menu.clear ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 120 } }
    }

    Item {
        id: panel
        x: App.reduced ? 28 : 28 - (1 - slide.value) * (width + 56)
        y: 28
        width: menu.wide
        height: Math.max(body.y + body.height, foot.y + foot.height)
        opacity: App.reduced ? slide.value : 1

        // The page drops out of the bar, and what is under it out of the page.
        Spring { id: drop; to: menu.shown ? 1 : 0; response: App.reduced ? 0.09 : menu.shown ? 0.5 : 0.24; damping: menu.shown && !App.reduced ? 0.8 : 1 }
        Spring { id: bud; to: menu.shown && foot.wanted > 0 ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.46 : 0.26; damping: to && !App.reduced ? 0.8 : 1 }
        Spring { id: tall; to: body.wanted; response: App.reduced ? 0.09 : 0.36; damping: 0.86; near: 0.05 }
        Spring { id: long; to: foot.wanted > 0 ? foot.wanted : foot.last; response: App.reduced ? 0.09 : 0.36; damping: 0.86; near: 0.05 }
        Component.onCompleted: { drop.snap(0); bud.snap(0); tall.snap(body.wanted); long.snap(foot.wanted); }

        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons } // a press between its rows is not one outside it
        Glass {
            anchors.fill: parent
            under: beside.clear
            over: beside.frost
            liquid: true
            shade: "#0e0e10"
            tint: under ? 0.36 : 0.97
            lift: 0.05 * menu.stood // there is little light under it then
            most: 0.3
            rim: 1.2
            reach: 38
            radius: bar.height / 2
            corners: Qt.point(menu.corner, menu.corner)
            shapeA: Qt.vector4d(0, 0, width, bar.height)
            shapeB: Qt.vector4d(0, body.y, width, body.height)
            shapeC: Qt.vector4d(14 * (1 - foot.out), foot.y, width - 28 * (1 - foot.out), foot.height) // or its corners would show past the page's
            melt: Qt.point(70 * Math.max(0, 1 - drop.value), 70 * Math.max(0, 1 - bud.value) * foot.out) // inside the page it leaves no mark on it
        }

        // ---- The pages' icons ----
        Item {
            id: bar
            width: parent.width
            height: 88
            Lens {
                readonly property Item tab: tabs.made > menu.at ? tabs.itemAt(menu.at) : null
                span: tab && tab.width > 0 ? Qt.point(icons.x + tab.x, icons.x + tab.x + tab.width) : Qt.point(0, 0)
                inset: 8
                lit: !!tab && tab.lit
            }
            Row {
                id: icons
                x: 8
                y: 8
                Repeater {
                    id: tabs
                    property int made: 0
                    onItemAdded: made++
                    model: menu.pages.length
                    Press {
                        id: tab
                        required property int index
                        readonly property bool now: index === menu.at
                        label: menu.pages[index].title
                        width: (bar.width - 16) / menu.pages.length
                        height: bar.height - 16
                        landing: now
                        followsPointer: false
                        onActiveFocusChanged: if (activeFocus && !App.mouse) menu.turnTo(index)
                        onClicked: { menu.turnTo(index); if (App.mouse) forceActiveFocus(Qt.MouseFocusReason); else menu.enter(); }
                        Accessible.role: Accessible.PageTab
                        Accessible.selected: now
                        Spring { id: bright; to: tab.now || tab.hovered && App.mouse ? 1 : 0; response: App.reduced ? 0.09 : 0.3; damping: 1 }
                        readonly property color rest: "#d2d2d2"
                        readonly property color ink: Theme.mix(rest, Theme.primary, bright.value)
                        Icon { x: (parent.width - width) / 2; y: 8; name: menu.pages[tab.index].icon + (tab.now ? "-fill" : ""); size: 32; color: tab.ink }
                        Words { width: parent.width; y: 41; horizontalAlignment: Text.AlignHCenter; text: menu.pages[tab.index].title; size: 17; weight: Font.DemiBold; color: tab.ink }
                    }
                }
            }
        }

        // ---- The page ----
        Item {
            id: body
            readonly property Item open: { leaves.made; const l = leaves.itemAt(menu.at); return l ? l.item : null; }
            readonly property real wanted: open ? open.implicitHeight + 24 : 200
            // The most there still is of a page that is going.
            readonly property real parting: {
                let most = 0;
                for (let i = 0; leaves.made > 0 && i < leaves.count; ++i) { const l = leaves.itemAt(i); if (l && !l.now) most = Math.max(most, l.much); }
                return most;
            }
            // How far down there is glass for its rows, and none of the words on what runs out from under it.
            readonly property real room: height + (Math.min(height, foot.y - y + menu.apart) - height) * foot.opacity
            y: bar.height + menu.apart - (1 - drop.value) * 90
            width: parent.width
            height: Math.max(0, tall.value * Math.min(1, 0.2 + 0.8 * drop.value))
            opacity: Math.max(0, Math.min(1, drop.value * 2 - 0.9))
            clip: tall.moving || drop.moving
            Keys.onPressed: e => { if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) e.accepted = true; }
            Repeater {
                id: leaves
                property int made: 0
                model: menu.pages.length
                Loader {
                    id: leaf
                    required property int index
                    readonly property bool now: index === menu.at
                    x: 12
                    y: 12
                    width: body.width - 24
                    asynchronous: index !== menu.at
                    onLoaded: leaves.made++
                    enabled: now
                    // The old page is gone before the next can be read through it. How much there is of a page
                    // and where it lies are the same coming and going, so one turned back halfway goes on from there.
                    readonly property real pace: App.reduced ? 0.09 : now ? 0.36 : 0.14
                    readonly property alias slipped: slip.value
                    Spring { id: how; to: leaf.now ? 1 : 0; response: leaf.pace; damping: 1 }
                    Spring { id: slip; to: leaf.now || App.reduced ? 0 : leaf.index > menu.at ? 28 : -28; response: leaf.pace; damping: 1; near: 0.05 }
                    readonly property real much: Math.max(0, how.value * 1.25 - 0.25)
                    // Held back for the moment there is still something of the one before to be seen.
                    opacity: now && !App.reduced ? much * Math.max(0, 1 - 10 * body.parting) : much
                    visible: leaf.now || opacity > 0.004
                    transform: Translate { x: slip.value }
                    sourceComponent: menu.pages[index].body
                }
            }
        }

        // ---- The ways out, or a picture that was chosen and waits ----
        Item {
            id: foot
            readonly property real ways: menu.at === 0 ? outs.height : 0
            readonly property real wanted: menu.waits ? 96 : ways ? ways + 24 : 0
            property real last: 0
            readonly property real out: Math.max(0, Math.min(1, (y + height - body.y - body.height) / 40)) // of the page
            onWantedChanged: if (wanted > 0) last = wanted
            y: body.y + body.height + menu.apart * Math.min(1, bud.value) - (1 - bud.value) * 90
            width: parent.width
            height: Math.max(0, long.value * bud.value)
            opacity: Math.max(0, Math.min(1, bud.value * 2 - 0.9))
            visible: bud.value > 0.01
            clip: long.moving || bud.moving
            Keys.onPressed: e => { if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) e.accepted = true; }
            Action {
                id: go
                x: 12; y: 12
                width: parent.width - 24
                visible: opacity > 0.004
                opacity: menu.waits ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 140 } }
                enabled: menu.waits
                bright: true
                text: menu.restaged ? "Switch to " + menu.picked : "Reconnect at " + (menu.mbps ? menu.mbps + " Mbps" : "automatic bitrate")
                textSize: Theme.caption + 1
                onClicked: menu.apply()
            }
            // They belong to the first page, and come and go with it.
            Leaf {
                id: outs
                readonly property Item first: leaves.count > 0 ? leaves.itemAt(0) : null
                x: 12 + (first ? first.slipped : 0)
                y: 12
                width: parent.width - 24
                room: foot.height
                enabled: menu.at === 0
                visible: opacity > 0.004
                opacity: first ? first.opacity : 0
                Line { icon: "sign-out-bold"; title: "Leave Game Running"; onClicked: App.player.leave() }
                Line { icon: "x"; title: "End Game"; danger: true; onClicked: menu.askEnd() }
            }
        }
        // The one highlight of all its rows, on either glass.
        Glide { opacity: body.opacity; past: 24; inset: 0; radius: menu.corner - 12; strength: 0.13 } // runs along the corner it lies in
    }

    // ---- Game ----
    component Leaf: Column { property real room: Infinity; width: parent ? parent.width : 0 }
    // A row is there once the glass has come far enough for it, and gone before the edge would cut its words.
    component Note: Words { opacity: Math.max(0, Math.min(1, ((parent?.room ?? Infinity) - y - height) / 14)); x: 28; topPadding: 20; bottomPadding: 6; size: 21; weight: Font.DemiBold; color: "#c4c4c4"; Accessible.role: Accessible.Heading }
    component Line: Entry { opacity: (enabled || !parent || !parent.enabled ? 1 : 0.38) * Math.max(0, Math.min(1, ((parent?.room ?? Infinity) - y - height) / 14)); soft: "#dedede"; height: detail ? implicitHeight : 66 }

    Component {
        id: game
        Leaf {
            room: body.room
            Item { width: 1; height: 18 }
            Words { x: 28; width: parent.width - 56; text: App.player.game.valid ? App.player.game.title : "Game"; size: 36; weight: Font.Bold; wrapMode: Text.WordWrap; maximumLineCount: 2; lineHeight: 0.98; Accessible.role: Accessible.Heading }
            // How long it has been, and how much of the session is left against the longest the plan allows.
            Item {
                width: parent.width
                height: App.player.sessionLeft !== "" ? 82 : menu.played ? 48 : 16
                readonly property color ink: App.player.sessionLow ? "#ffc74d" : Theme.primary
                Words {
                    id: lasting
                    readonly property string whole: /^\d/.test(menu.played) ? "Playing for " + menu.played : menu.played ? "Just started" : ""
                    x: 28; y: 8
                    width: parent.width - 56 - (remains.visible ? remains.implicitWidth + 16 : 0)
                    text: measure.advanceWidth <= width ? whole : menu.played // with little room, the time alone
                    size: Theme.detail; color: "#c4c4c4"; font.features: ({ "tnum": 1 })
                    TextMetrics { id: measure; font: lasting.font; text: lasting.whole }
                }
                Words { id: remains; visible: App.player.sessionLeft !== ""; x: menu.played ? parent.width - 28 - width : 28; y: 8; text: App.player.sessionLeft + " left"; size: Theme.detail; weight: Font.DemiBold; color: parent.ink; font.features: ({ "tnum": 1 }) }
                Rectangle {
                    visible: App.player.sessionLeft !== ""
                    x: 28; y: 48
                    width: parent.width - 56
                    height: 6
                    radius: 3
                    color: "#30ffffff"
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: App.player.sessionLeft + " left in this session"
                    Rectangle { width: Math.max(6, parent.width * (1 - App.player.sessionUsed)); height: 6; radius: 3; color: parent.parent.ink }
                }
            }
            Line { landing: true; icon: "play"; title: "Resume"; onClicked: menu.leave() }
            Line { icon: "cursor-text"; title: "Type in the Game"; onClicked: typing.active = true }
            Line { icon: "arrow-clockwise"; title: "Refresh Picture"; onClicked: { App.player.refreshPicture(); menu.leave(); } }
            Line { icon: "arrows-clockwise"; title: "Reconnect"; onClicked: App.player.renew() }
            Line { icon: "arrows-out-simple"; title: "Full Screen"; toggles: true; on: menu.Window.window?.full ?? false; onClicked: menu.Window.window.toggleFull() }
        }
    }
    Component {
        id: stream
        Leaf {
            room: body.room
            Line {
                landing: true
                title: "Resolution"; value: Name.lines(menu.lines); picks: true
                onClicked: menu.choose(title, [2160, 1440, 1080, 720].map(n => ({ value: n, text: Name.lines(n), can: App.player.modeAllowed(n, 60), note: App.player.modeNote(n, 60) })),
                    () => menu.preset(menu.lines), v => { menu.lines = v === menu.preset(menu.playing.width) ? menu.playing.width : v; menu.fps = App.player.rateFor(v, menu.fps); })
            }
            Line {
                title: "Frame Rate"; value: menu.fps + " fps"; picks: true
                onClicked: menu.choose(title, Name.rates.map(n => ({ value: n, text: n + " fps", can: App.player.modeAllowed(menu.lines, n), note: App.player.modeNote(menu.lines, n) })), () => menu.fps, v => menu.fps = v)
            }
            Slide {
                width: parent.width; below: true; soft: "#dedede"
                opacity: Math.max(0, Math.min(1, (parent.room - y - height) / 14))
                title: "Bitrate"; said: Name.bitrate(menu.mbps); label: title + ", " + said
                from: 0; to: menu.rates.length - 1
                value: menu.rates.reduce((best, n, i) => Math.abs(n - menu.mbps) < Math.abs(menu.rates[best] - menu.mbps) ? i : best, 0)
                onMoved: i => menu.mbps = menu.rates[i]
            }
            Line {
                title: "Upscaling"; value: Name.upscaling[menu.s.upscaling]; picks: true
                onClicked: menu.choose(title, Name.options(Name.upscaling), () => menu.s.upscaling, v => menu.s.upscaling = v)
            }
            Note { text: "From the Next Launch" }
            Line {
                // Leaving a tab disables all its rows, without changing the membership.
                readonly property bool allowed: { App.model.plan; App.model.tier; return App.player.finerHudAllowed(); }
                title: "HUD Sharpness"
                enabled: allowed
                detail: allowed ? "" : (App.model.plan, App.player.lockedNote())
                toggles: true
                on: allowed && menu.s.hudSharpness
                onClicked: menu.s.hudSharpness = !menu.s.hudSharpness
            }
            Line { title: "NVIDIA Reflex"; toggles: true; on: menu.s.reflex; onClicked: menu.s.reflex = !menu.s.reflex }
        }
    }
    Component {
        id: sound
        Leaf {
            room: body.room
            Slide { height: 66; landing: true; soft: "#dedede"; width: parent.width; title: "Volume"; said: Name.percent(menu.s.volume); label: title + ", " + said; from: 0; to: 100; step: 5; value: menu.s.volume; onMoved: v => menu.s.volume = v }
            Line { title: "Mute"; toggles: true; on: App.player.muted; onClicked: App.player.muted = !App.player.muted }
            Line { title: "Mute in the Background"; toggles: true; on: menu.s.muteAway; onClicked: menu.s.muteAway = !menu.s.muteAway }
        }
    }
    Component {
        id: numbers
        Leaf {
            room: body.room
            Line { landing: true; title: "Show"; value: Name.stats[menu.s.stats] ?? "Off"; picks: true; onClicked: menu.choose(title, Name.options(Name.stats), () => menu.s.stats, v => menu.s.stats = v) }
            Line { title: "Position"; enabled: menu.s.stats !== "off"; value: Name.corners[menu.s.statsCorner] ?? "Top right"; picks: true; onClicked: menu.choose(title, Name.options(Name.corners), () => menu.s.statsCorner, v => menu.s.statsCorner = v) }
        }
    }
    Component {
        id: controls
        Leaf {
            room: body.room
            id: feel
            readonly property var speeds: [0.35, 0.5, 0.7, 1, 1.3, 1.6, 2]
            Line { landing: true; title: "Send System Keys"; toggles: true; on: menu.s.keyboardGrab; onClicked: menu.s.keyboardGrab = !menu.s.keyboardGrab }
            Note { text: "Controller" }
            Line { title: "Mouse Mode"; detail: "Clicking both sticks does this too"; enabled: App.pads.count > 0; toggles: true; on: App.pads.pointer; onClicked: App.pads.pointer = !App.pads.pointer }
            Line { title: "Stick Dead Zone"; value: Name.percent(menu.s.deadZone); picks: true; onClicked: menu.choose(title, [0, 5, 10, 15, 20, 25].map(n => ({ value: n, text: Name.percent(n), note: n === 10 ? "Default" : "" })), () => menu.s.deadZone, v => menu.s.deadZone = v) }
            Line { title: "Vibration"; value: Name.vibration[menu.s.vibration] ?? "Full"; picks: true; onClicked: menu.choose(title, [100, 50, 0].map(n => ({ value: n, text: Name.vibration[n] })), () => menu.s.vibration, v => menu.s.vibration = v) }
            Line {
                title: "Mouse Mode Speed"; value: Math.round(menu.s.mouseSpeed * 100) + "%"; picks: true
                onClicked: menu.choose(title, feel.speeds.map(v => ({ value: v, text: Math.round(v * 100) + "%", note: v === 1 ? "Default" : "" })), () => feel.speeds.find(v => Math.abs(v - menu.s.mouseSpeed) < 0.01) ?? 1, v => menu.s.mouseSpeed = v)
            }
        }
    }
    Component {
        id: overlay
        StreamOverlay {
            now: menu.stoodBack
            corner: menu.corner - 12
            onWantsGone: name => { erasing.name = name; erasing.active = true; }
            room: menu.height - bar.height - menu.apart - 24 - 2 * panel.y
            rests: Qt.point(28 + 12, panel.y + bar.height + menu.apart + 12)
        }
    }

    Loader {
        id: choice
        property var ask: null
        anchors.fill: parent
        active: false
        sourceComponent: MenuPick { page: menu.source; edge: menu.edge; row: choice.ask.row; options: choice.ask.options; read: choice.ask.read; write: choice.ask.write; onClosed: choice.active = false }
    }
    Loader { id: typing; anchors.fill: parent; active: false; sourceComponent: StreamTyping { behind: menu.behind; onClosed: typing.active = false } }
    Loader {
        id: erasing
        property string name
        property bool agreed: false
        anchors.fill: parent
        active: false
        onActiveChanged: if (active) agreed = false
        sourceComponent: Confirm {
            behind: menu.behind
            question: "Delete " + erasing.name + "?"
            about: "Its filters and what they are set to will be lost."
            yes: "Delete"
            onAgreed: erasing.agreed = true
            onClosed: { const page = leaves.itemAt(5).item, sure = erasing.agreed; erasing.active = false; if (sure) page.erase(); }
        }
    }
    Loader {
        id: ending
        anchors.fill: parent
        active: false
        sourceComponent: EndDialog { behind: menu.behind; game: App.player.game.valid ? App.player.game.title : "this game"; onAgreed: if (App.player.phase === Player.Live) App.player.quit(); onClosed: ending.active = false }
    }
}
