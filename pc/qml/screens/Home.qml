import QtQuick
import Kumori

Item {
    id: home
    property bool current: true
    property alias at: view.at
    readonly property var app: App.model
    // The banner turns through the game to go back to and the last ones played.
    property int turn: 0
    property int revision: 0
    readonly property int turns: app.banners.count
    readonly property var hero: { revision; return app.banners.at(turn); }
    readonly property bool heroRunning: { app.running; return hero.valid && app.isRunning(hero); }
    // Something goes on in the cloud that is not in the catalogue. All there is to do about it is to end it.
    readonly property bool elsewhere: { app.running; revision; const first = app.banners.at(0); return app.heroRunning && !(first.valid && app.isRunning(first)); }
    Connections {
        target: home.app.banners
        // The same game stays up when the list is read again, unless one has started.
        function onModelReset() {
            const id = home.hero.valid ? home.hero.id : "";
            let at = 0;
            if (!home.app.heroRunning) for (let i = 0; i < home.turns; ++i) if (home.app.banners.at(i).id === id) at = i;
            home.turn = at;
            home.revision++;
            words.settle();
        }
    }
    readonly property bool ready: !app.empty
    readonly property real shelfHeight: 45 + Theme.group + Theme.artHeight(view.width) + Theme.clearance + Theme.section

    function toTop() { view.scrollTo(0); }
    function first() { if (ready && hero.valid) play.forceActiveFocus(); else App.enter(home); }

    Status {
        anchors.centerIn: parent
        visible: !home.ready && home.app.problem !== ""
        kind: "error"
        title: "Couldn\u2019t reach GeForce NOW"
        message: home.app.problem
        Action { text: "Try Again"; icon: "arrow-clockwise"; onClicked: App.model.load() }
    }
    Status {
        anchors.centerIn: parent
        visible: !home.ready && home.app.problem === "" && home.app.loaded
        kind: "empty"
        title: "Nothing to play yet"
        Action { text: "Search Games"; icon: "magnifying-glass"; onClicked: Nav.goTo("search") }
        Action { text: "Reload"; icon: "arrow-clockwise"; onClicked: App.model.load() }
    }
    Status {
        anchors.centerIn: parent
        visible: !home.ready && home.app.problem === "" && !home.app.loaded
        title: "Loading your games"
    }

    Page {
        id: view
        anchors.fill: parent
        current: home.current
        visible: home.ready
        spacing: 0

        Item {
            id: banner
            width: view.width
            height: Math.min(Theme.h, Theme.w * 9 / 16) - home.shelfHeight - Theme.medium // a taller window shows more rows

            // The banner's picture fills the window from the top, just as the game's page draws it,
            // so opening the page moves nothing. It steps back while another game is looked at.
            // While the page opens or closes, this one moves along with the page's.
            HeroArt {
                id: art
                width: parent.width
                height: Theme.h
                game: home.hero
                transform: [
                    Scale { origin.x: art.width / 2; origin.y: art.height * 0.3; xScale: banner.opening ? 1 + 0.12 * Nav.motion.sinkZoom : 1; yScale: xScale },
                    Translate { y: banner.opening ? view.at * Nav.motion.grow - 32 * Nav.motion.sinkZoom : 0 }
                ]
            }
            // The next one is ready before it is asked for.
            // Drawn a point large and under everything, it is on the graphics card by then too.
            Image {
                z: -1
                width: 1; height: 1
                visible: status === Image.Ready && art.opacity === 1
                asynchronous: true
                mipmap: true
                readonly property var game: home.turns > 1 ? home.app.banners.at((home.turn + 1) % home.turns) : null
                source: rounds.running && game && game.valid ? game.hero || game.card : ""
                sourceSize: Qt.size(0, Math.ceil(Theme.h * Theme.density / 90) * 90)
            }
            function go(by) { turnTo((home.turn + by + home.turns) % home.turns, by); }
            function turnTo(i, by) {
                if (i === home.turn || home.turns < 2 || opening) return;
                words.way = by > 0 ? 1 : -1;
                turnedAt = Date.now();
                home.turn = i;
                if (App.reduced) words.settle(); else words.leave();
                rounds.restart();
            }
            property real turnedAt: 0
            // By itself it goes round twice and then rests, so that a window left open does nothing.
            property int alone: 0
            readonly property bool held: over.hovered && App.mouse && controls.hovered || play.pressed
            HoverHandler { id: over; onHoveredChanged: banner.alone = 0 }
            Timer {
                id: rounds
                interval: 9000
                repeat: true
                running: home.turns > 1 && home.current && home.visible && view.at < 40 && !banner.held && !App.player.active && Nav.looked === "" && Nav.held === "" && Nav.scope !== null && banner.Window.active && banner.alone < 2 * home.turns
                onTriggered: { banner.alone++; banner.go(1); }
            }
            // A press meant for the game that has just turned away does nothing.
            function sure() { return Date.now() - turnedAt > 350; }
            WheelHandler {
                orientation: Qt.Horizontal
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: e => { if (Math.abs(e.angleDelta.x) > 40 && Date.now() - banner.turnedAt > 500) banner.go(e.angleDelta.x < 0 ? 1 : -1); }
            }
            Under { id: copy; sourceItem: art; shown: art.opacity; live: home.visible && home.current && !App.player.active && view.at < banner.height }
            // The page takes the name, the line under it and Play along from where they are here, so
            // these are not drawn while it does. The rest makes way.
            readonly property bool opening: Nav.motion !== null && Nav.motion.artVisible && Nav.motion.sinks && Nav.motion.source === "hero|" + home.hero.id && !App.reduced
            readonly property real taken: opening ? 0 : 1
            readonly property real aside: opening ? Math.max(0, 1 - Nav.motion.grow * 5) : 1
            function frames(id) {
                if (id !== home.hero.id) return null;
                const t = name.mapToItem(Nav.scopeRoot, 0, 0), p = play.mapToItem(Nav.scopeRoot, play.width / 2, play.height / 2), d = details.mapToItem(Nav.scopeRoot, 0, 0);
                return { x: t.x, y: t.y, base: name.baselineOffset, size: name.fontInfo.pixelSize, line: tags.mapToItem(Nav.scopeRoot, 0, 0).y, scroll: view.at, play: Qt.rect(p.x - play.width / 2, p.y - play.height / 2, play.width, play.height), details: Qt.rect(d.x, d.y, details.width, details.height) };
            }
            Component.onCompleted: Nav.banner = banner
            Component.onDestruction: if (Nav.banner === banner) Nav.banner = null

            Column {
                id: words
                // What they say follows the picture a moment later, so the old name is never on the new art.
                property var said: home.hero
                property int way: 1
                property real there: 1
                Component.onCompleted: said = home.hero // no longer bound to it, or the first turn shows the next name at once
                function settle() { leaving.stop(); coming.stop(); said = home.hero; there = 1; drift.snap(0); }
                function leave() { coming.stop(); drift.to = -26 * way; leaving.restart(); }
                NumberAnimation { id: leaving; target: words; property: "there"; to: 0; duration: 130; easing.type: Easing.OutQuad; onFinished: { words.said = home.hero; drift.snap(52 * words.way); drift.to = 0; coming.restart(); } }
                NumberAnimation { id: coming; target: words; property: "there"; to: 1; duration: 320; easing.type: Easing.OutCubic }
                Spring { id: drift; response: 0.5; damping: 0.92; near: 0.05 }
                HoverHandler { id: controls }
                opacity: banner.opening ? 1 : there
                x: Theme.safeX + (banner.opening ? 0 : drift.value)
                width: 880
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Theme.medium
                spacing: Theme.medium
                Words { visible: home.heroRunning; opacity: banner.aside; text: "Still running"; size: Theme.callout - 2; weight: Font.DemiBold; color: Theme.secondary }
                // The page's name at three quarters of its size, and otherwise the same.
                Words {
                    id: name
                    visible: words.said.valid
                    opacity: banner.taken
                    width: Math.min(1300, view.width - 2 * Theme.safeX) * 0.76
                    text: words.said.title
                    size: Theme.hero
                    weight: Font.Bold
                    font.letterSpacing: -1.9
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    fontSizeMode: Text.Fit
                    minimumPixelSize: 46
                    height: Math.min(implicitHeight, 185)
                    verticalAlignment: Text.AlignBottom
                    lineHeight: 0.98
                    Accessible.role: Accessible.Heading
                }
                Words { id: tags; visible: text !== ""; opacity: banner.taken; text: words.said.line; size: Theme.detail; weight: Font.Medium; color: Theme.secondary }
                Row {
                    spacing: 20
                    topPadding: Theme.small
                    Action {
                        id: play
                        main: true
                        under: Nav.ground; over: copy
                        visible: home.hero.valid
                        opacity: banner.taken
                        landing: true
                        icon: "play"
                        text: home.heroRunning ? "Resume" : "Play"
                        minimum: 200
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: if (banner.sure()) App.player.play(home.hero)
                        Keys.onLeftPressed: banner.go(-1)
                    }
                    Action {
                        id: details
                        visible: home.hero.valid
                        opacity: banner.aside
                        icon: "info"
                        under: Nav.ground; over: copy
                        text: "Details"
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: if (banner.sure()) { words.settle(); view.halt(); Nav.openGame(home.hero, "hero|" + home.hero.id); }
                        Keys.onRightPressed: e => { if (home.heroRunning) e.accepted = false; else banner.go(1); }
                    }
                    Action {
                        visible: home.heroRunning
                        opacity: banner.aside
                        text: "End Game"
                        under: Nav.ground; over: copy
                        danger: true
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: {
                            if (!banner.sure()) return;
                            const game = home.hero;
                            Nav.ask(game.title, () => App.player.quitRunning(game));
                        }
                        Keys.onRightPressed: banner.go(1)
                    }
                }
            }

            Glass {
                visible: home.elsewhere && opacity > 0
                opacity: banner.aside
                x: Theme.safeX
                y: 140
                width: note.width + 28 + 8
                height: 72
                radius: height / 2
                under: Nav.ground; over: copy
                open: 0.3; most: 0.36; lift: 0.05
                Row {
                    id: note
                    x: 28
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 14
                    Icon { name: "monitor"; size: 30; anchors.verticalCenter: parent.verticalCenter }
                    Words { text: "A game is running on another device"; size: Theme.caption; weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter }
                    Item { width: 10; height: 1 }
                    Action {
                        under: Nav.ground; over: copy
                        text: "End Game"
                        textSize: Theme.caption
                        danger: true
                        height: 56
                        inset: 26
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: { const target = home.app.bannerToEnd(); Nav.ask("this game", () => App.player.quitRunning(target)); }
                    }
                }
            }
            Row {
                id: dots
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Theme.medium
                visible: home.turns > 1
                opacity: banner.aside
                Repeater {
                    model: home.turns
                    Press {
                        id: dot
                        required property int index
                        readonly property bool on: index === home.turn
                        label: (index + 1) + " of " + home.turns + ", " + home.app.banners.at(index).title
                        activeFocusOnTab: false
                        followsPointer: false
                        width: 22 + 20 * long.value
                        height: 36
                        onClicked: banner.turnTo(index, index - home.turn)
                        Accessible.role: Accessible.PageTab
                        Accessible.selected: on
                        Spring { id: long; to: dot.on ? 1 : 0; response: App.reduced ? 0.09 : 0.4; damping: 0.86 }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 10 + 20 * Math.max(0, long.value)
                            height: 10
                            radius: 5
                            color: "white"
                            opacity: 0.36 + 0.6 * Math.max(0, Math.min(1, long.value)) + (dot.hovered && !dot.on ? 0.24 : 0)
                        }
                    }
                }
            }
            Turner { icon: "caret-left"; label: "Previous game"; x: 24; onClicked: banner.go(-1) }
            Turner { icon: "caret-right"; label: "Next game"; x: parent.width - width - 24; onClicked: banner.go(1) }

            function show() {
                if (home.hero.valid) Nav.backdrop = home.hero;
                Nav.column = -1;
                if (!App.mouse) view.scrollTo(0);
            }
        }

        Item { width: 1; height: Theme.section }

        // Something went wrong while there is plenty on screen: say so without taking it away.
        Item {
            visible: home.app.problem !== ""
            width: view.width
            height: 104 + Theme.section
            Rectangle {
                x: Theme.safeX
                width: parent.width - 2 * Theme.safeX
                height: 104
                radius: Theme.panelRadius
                color: Theme.grouped
                Words { x: 32; anchors.verticalCenter: parent.verticalCenter; width: parent.width - retry.width - 96; text: home.app.problem; size: 27; color: Theme.secondary; wrapMode: Text.WordWrap; maximumLineCount: 2 }
                Action { id: retry; anchors.right: parent.right; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter; height: 64; text: "Try Again"; icon: "arrow-clockwise"; onActiveFocusChanged: if (activeFocus && !App.mouse) view.reveal(retry, 20, 20); onClicked: App.model.load() }
            }
        }

        Repeater {
            model: home.app.home
            ShelfSlot {
                id: slot
                required property int index
                required property string title
                required property var games
                width: view.width
                height: home.shelfHeight
                at: view.shelfAt
                placed: y > 0
                moving: view.moving
                sourceComponent: Shelf {
                    width: slot.width
                    title: slot.title
                    games: slot.games
                    place: "home" + slot.index
                    page: view
                }
            }
        }
    }
    // With the mouse nothing holds focus, so the banner has its picture back as soon as it is on
    // screen and no card is open.
    readonly property bool bannerSeen: current && App.mouse && Nav.looked === "" && Nav.held === "" && view.at < banner.height * 0.6
    Timer { interval: 300; running: home.bannerSeen && home.hero.valid && !(Nav.backdrop && Nav.backdrop.id === home.hero.id); onTriggered: Nav.backdrop = home.hero }
    onHeroChanged: if (hero.valid && (!Nav.backdrop || view.at < 10)) Nav.backdrop = hero
    Component.onCompleted: if (hero.valid && !Nav.backdrop) Nav.backdrop = hero

    component Turner: Press {
        id: turner
        property string icon
        width: 68
        height: 68
        y: Math.round(Math.min(banner.height * 0.5, banner.height - 440)) // above a name of two lines, on small screens too
        activeFocusOnTab: false
        followsPointer: false
        enabled: home.turns > 1 && !banner.opening
        opacity: Math.min(1, seen.value) * banner.aside
        visible: opacity > 0.01
        scale: (App.reduced ? 1 : 0.86 + 0.14 * seen.value) * (1 - 0.06 * dip.value)
        Spring { id: seen; to: over.hovered && App.mouse && home.turns > 1 ? 1 : 0; response: App.reduced ? 0.09 : 0.34; damping: 0.86 }
        Spring { id: dip; to: turner.pressed ? 1 : 0; response: 0.2; damping: 1 }
        Spring { id: warm; to: turner.hovered ? 1 : 0; response: App.reduced ? 0.09 : 0.26; damping: 1 }
        Glass { anchors.fill: parent; under: Nav.ground; over: copy; radius: width / 2; tint: 0; open: 0.3; most: 0.4; lift: 0.09; rim: 1; glow: warm.value }
        Icon { anchors.centerIn: parent; name: turner.icon; size: 32; color: Theme.primary }
    }
}
