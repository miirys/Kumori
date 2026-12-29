import QtQuick
import Kumori

// A game: its wide art with its logo on it. Pointed at or focused it comes up, and the logo makes room
// for a few words. Everything follows one spring, so closing is opening run backwards and it can turn
// round at any point.
Press {
    id: card

    property var game
    property string source      // names the tile, for its page to grow out of and go back into
    property real posterWidth: 220
    property real posterHeight: 330
    property bool showsOnBackdrop: true
    readonly property bool held: Nav.held === source && !returned
    property bool returned: false
    property bool over: false // the pointer has rested here
    readonly property bool open: held || (App.mouse ? over : activeFocus)
    property bool warm: false
    readonly property real p: Math.max(0, Math.min(1, spring.value))
    readonly property bool running: App.model.running.length > 0 && App.model.isRunning(game)

    label: [game.title, running ? "Still running" : game.line].filter(s => s).join(", ")
    followsPointer: false
    reach: 18 // half the gap, so that a row has no dead places
    width: posterWidth
    height: posterHeight
    // In whole steps: each time an order changes, Qt walks through every item there is. Two that change
    // places do so halfway, when neither stands out over the other.
    z: p > 0.5 ? 2 : p > 0.001 || lift.value > 0.001 ? 1 : 0

    readonly property real full: App.reduced ? 1 : 1.08 // how large it is once open

    property Item row: null     // the shelf it is on, and its place there
    property Item place: null
    property real veil: 0       // how far out of sight its row has it, less than 0 at the top
    property real there: 1      // and how much of its picture is to be seen
    // One that is pointed at or has focus is always clear.
    readonly property real dim: veil === 0 ? 0 : veil * (1 - lift.value)

    signal opened()
    signal closed()

    // Its words while it is held up for its page, which takes them along and brings them back: where they
    // stand in the card and what they say.
    readonly property bool lent: mine && !App.reduced && Nav.motion.artVisible && !Nav.motion.sinks && Nav.motion.origin.width > 0
    // Where the logo has not come yet, the name goes there and back, and stays until the card is down again.
    property bool wrote: false
    function lend() {
        const f = words.item;
        if (!f) return null;
        const shown = f.name.visible;
        if (!f.drawn) wrote = true;
        const at = i => { const o = i.mapToItem(f, 0, 0); return { x: o.x, y: o.y, width: i.width * i.scale, height: i.height * i.scale }; };
        const w = f.about.item, told = i => Object.assign(at(i), { text: i.text, base: i.baselineOffset, drawn: i.contentWidth, lines: i.lineCount, color: i.color });
        return { width: width, logo: f.drawn ? Object.assign(at(f.logo), { source: f.logo.source, asked: f.asked }) : null, name: Object.assign(told(f.name), { shown: shown }),
            line: w && w.line.text ? told(w.line) : null, about: w && w.summary.text ? told(w.summary) : null, lit: f.lit };
    }
    // Once it is down and the logo is there, the name goes and the logo comes, one after the other.
    readonly property bool swaps: wrote && p === 0 && words.item !== null && words.item.logo.status === Image.Ready
    property real ink: 1
    onSwapsChanged: if (swaps) swapping.restart(); else { swapping.stop(); ink = 1; }
    NumberAnimation { id: swapping; target: card; property: "ink"; to: 0; duration: App.reduced ? 90 : 130; easing.type: Easing.OutQuad; onFinished: card.wrote = false }
    // Where it is drawn at this moment, for a page that sets off from it.
    function drawn() {
        const o = mapToItem(Nav.scopeRoot, 0, 0);
        return Qt.rect(o.x, o.y, width * scaler.xScale, height * scaler.yScale);
    }
    function frame() {
        // As it is once open, whatever it is doing now.
        // Only a press still counts, since the page starts from there.
        const size = full * give;
        const o = mapToItem(Nav.scopeRoot, 0, 0), up = shift + (App.reduced ? 0 : 10);
        return Qt.rect(o.x + scaler.origin.x * (scaler.xScale - size), o.y + height * (scaler.yScale - size) / 2 - up, width * size, height * size);
    }

    // Its page has closed. With the pointer still on it, the card stays as it is.
    function back() { if (App.mouse) over = App.pointsAt(card); }

    onOpenChanged: {
        if (open) {
            warm = true;
            opened(); // before the last one hears of it, so that its row does not settle first
            if (showsOnBackdrop) { Nav.backdrop = game; Nav.looked = source; }
        } else {
            if (Nav.looked === source) Nav.looked = "";
            closed();
        }
    }
    onActiveFocusChanged: if (activeFocus && Nav.held === source) { back(); returned = true; }
    Connections {
        target: Nav
        function onHeldChanged() {
            if (Nav.held !== card.source) card.returned = false;
        }
    }
    property string known // the name it goes by in Nav.tiles; a row hands its cards other games
    function enrol() {
        if (known === source) return;
        if (Nav.tiles[known] === card) delete Nav.tiles[known];
        Nav.tiles[source] = card;
        const was = known;
        known = source;
        if (was && Nav.looked === was) Nav.looked = open ? source : "";
    }
    onSourceChanged: enrol()
    onGameChanged: if (open && showsOnBackdrop && known && !Nav.held) Nav.backdrop = game
    Component.onCompleted: { enrol(); if (!passed) stops = true; ask(); if (open) { warm = true; spring.snap(1); } }
    Component.onDestruction: { if (Nav.tiles[known] === card) delete Nav.tiles[known]; if (Nav.looked === known) Nav.looked = ""; }
    onClicked: Nav.openGame(game, source)

    // The card under the pointer lifts at once, however fast the pointer goes, and opens as soon
    // as it slows down. A page or a row that carries a card under a pointer lying still does
    // neither.
    property bool reached: false // the pointer came here, rather than the card to it
    onPointedAtChanged: reached = pointedAt && App.moving
    property bool away: false // out over the edge of its row
    readonly property bool aimed: pointedAt && !away && !(Nav.scrolling && (!row || !row.page || row.page.quick)) && (reached || App.moving)
    readonly property bool wanted: aimed && !App.rushing
    onWantedChanged: if (wanted) { Qt.callLater(stay); leave.stop(); take(); }
    function stay() { if (pointedAt) reached = true; } // later, since `wanted` depends on it
    onHoveredChanged: { if (hovered) leave.stop(); else leave.restart(); }
    function take() {
        over = true;
        forceActiveFocus(Qt.MouseFocusReason);
    }
    // It stays open while the pointer rushes on, so that it closes together with the next one
    // opening and not before.
    Timer { id: leave; interval: 110; repeat: true; onTriggered: if (!App.rushing) { stop(); card.over = false; } }
    // The one before closes in the same moment the next one opens, so together they take up as
    // much room as before and the rest of the row stands still.
    Connections {
        target: Nav
        enabled: card.over
        function onLookedChanged() { if (Nav.looked !== "" && Nav.looked !== card.source) { leave.stop(); card.over = false; } }
    }
    // A press before it has opened goes straight in.
    onPressedChanged: if (pressed && hovered) { over = true; forceActiveFocus(Qt.MouseFocusReason); }

    Spring { id: spring; to: card.open ? 1 : 0; response: App.reduced ? 0.09 : 0.44; damping: App.reduced ? 1 : card.open ? 0.7 : 0.9 }
    Spring { id: lift; to: card.aimed || card.open ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.12 : 0.36; damping: 1 }
    Spring { id: dip; to: card.pressed ? 1 : 0; response: card.pressed ? 0.16 : 0.36; damping: card.pressed || App.reduced ? 1 : 0.55 }
    readonly property real give: App.reduced ? 1 : 1 - 0.028 * dip.value // under a press
    // The art follows the pointer a little, and light lies on it there. Both are gone by the time
    // its page grows out of it, which shows the art as it is.
    Spring { id: life; to: card.over && App.mouse && !card.pressed && !card.held && !App.reduced ? 1 : 0; response: card.pressed || card.held ? 0.14 : 0.46; damping: 1; near: 0.002 }
    readonly property real shift: App.reduced ? 0 : 30 * dim - 3 * lift.value - 7 * spring.value

    // ---- The light in its rim ----

    // Once up it has a rim of glass, and the light goes round it.
    Gleam { id: gleam; piece: card; radius: Theme.artRadius; lit: (card.aimed || card.open) && !card.held; sudden: card.held }

    // ---- Under a game's page ----
    readonly property bool mine: Nav.motion && Nav.motion.source === source
    property int index: 0
    opacity: mine && !App.reduced && Nav.motion.hidesTile ? 0 : (veil === 0 ? 1 : there + (1 - there) * Math.max(0, Math.min(1, lift.value))) * (1 - 0.22 * (row ? row.hush : 0) * (1 - Math.max(p, lift.value)))

    // While the page's picture dissolves into this tile, the tile is drawn where the picture is.
    readonly property bool rides: mine && !App.reduced && Nav.motion.artVisible && !Nav.motion.sinks && Nav.motion.cover < 1
    transform: [
        Scale {
            id: scaler
            origin.x: card.posterWidth / 2
            origin.y: card.height / 2
            xScale: (App.reduced ? 1 : (1 + 0.025 * lift.value + 0.055 * spring.value) * (1 - 0.03 * (card.row ? card.row.hush : 0) * (1 - card.p)) * (1 - 0.06 * Math.abs(card.dim)) * card.give) * (card.mine ? 1 + 0.1 * Nav.motion.tileCatch : 1)
            yScale: xScale
        },
        Scale {
            origin.x: card.width / 2
            origin.y: card.height / 2
            xScale: card.rides ? 1 + Nav.motion.grow * (Theme.w / Math.max(1, card.width * card.full) - 1) : 1
            yScale: xScale
        },
        Translate {
            x: (card.rides ? Nav.motion.grow * (Theme.w / 2 - Nav.motion.origin.x - Nav.motion.origin.width / 2) : 0)
            y: card.shift + (card.rides ? Nav.motion.grow * (Theme.h / 2 - Nav.motion.origin.y - Nav.motion.origin.height / 2) : 0)
        }
    ]

    Shadow {
        radius: Theme.artRadius
        blur: 64
        drop: 24
        readonly property real depth: Math.max(card.p, 0.7 * lift.value)
        color: Qt.rgba(0, 0, 0, 0.7 * depth)
        visible: depth > 0.01
    }

    ShaderEffect {
        id: picture
        anchors.fill: parent
        opacity: 1 - 0.08 * Math.max(0, dip.value)
        fragmentShader: "qrc:/shaders/card.frag.qsb"
        readonly property color empty: Theme.placeholder
        readonly property size size: Qt.size(width, height)
        readonly property real radius: Theme.artRadius
        readonly property variant art: posterArt
        readonly property real aspect: posterArt.implicitHeight > 0 ? posterArt.implicitWidth / posterArt.implicitHeight : 0
        readonly property real amount: posterArt.shown
        readonly property real shade: 0.8 + 0.2 * card.p
        readonly property real deep: 0.72 + 0.7 * card.p
        readonly property real lean: Theme.lean
        // Where the pointer is, from -1 to 1 across the card, and how much it counts.
        readonly property vector3d eye: life.value > 0 && card.row && card.place ? Qt.vector3d(Math.max(-1, Math.min(1, (card.row.eyeX - card.place.about) / card.width * 2 - 1)), Math.max(-1, Math.min(1, card.row.eyeY / card.height * 2 - 1)), life.value) : Qt.vector3d(0, 0, 0)
        readonly property real rim: gleam.amount
        readonly property real head: gleam.head
        readonly property real run: gleam.run
        readonly property point fold: card.row ? card.row.fold : Qt.point(120, 1e4)
        readonly property real glow: 0.12 * lift.value * (1 - card.p)
    }
    Image {
        id: posterArt
        visible: false
        asynchronous: true
        mipmap: true
        // Resizing can request several sizes before the new window settles.
        // Keep sampling the loaded texture while a larger copy decodes.
        retainWhileLoading: true
        source: { const art = !card.stops ? "" : card.game.card || card.game.poster; return art ? "image://tile/" + encodeURIComponent(art) : ""; }
        // As card.frag enlarges it under the pointer. While its page is open and comes back into it, it is
        // larger for a moment, and the page has the picture with all its dots anyway.
        sourceSize.width: Math.max(card.mine ? 1280 : 0, Theme.wideSource(card.posterHeight * 1.022))
        property real shown: 0
        Behavior on shown { enabled: posterArt.waited; NumberAnimation { duration: App.reduced ? 90 : 180; easing.type: Easing.InOutQuad } }
        property bool waited: false
        onStatusChanged: { if (status === Image.Loading) waited = true; if (status === Image.Ready) shown = 1; }
        Component.onCompleted: if (status === Image.Ready) shown = 1
    }
    // On a row that a drag of the bar only goes past there is nothing to fetch.
    readonly property bool passed: row !== null && row.bound < 0
    property bool stops: false
    onPassedChanged: if (!passed) stops = true
    // Of all that is still to come, what is on screen comes first, and what has gone past last.
    readonly property bool seen: !row || (row.bound > 0 || row.bound === 0 && !row.out) && (!row.page || row.page.current)
    onSeenChanged: ask()
    function ask() {
        if (posterArt.status === Image.Loading) Artwork.first(posterArt.source, seen);
        if (words.item && words.item.logo.status === Image.Loading) Artwork.first(words.item.logo.source, seen);
    }
    // The logo lies on the art. When the card comes up it makes room for the words under it.
    Loader {
        id: words
        width: card.width
        height: card.height
        // The window's edge melts the art bit by bit, and letters all at once.
        opacity: card.lent ? 0 : card.row ? card.row.letters : 1
        sourceComponent: Item {
            id: face
            readonly property real edge: 26
            // With less motion the logo does not slide: it fades out below and in above.
            readonly property real up: App.reduced ? (card.p >= 0.5 ? 1 : 0) : spring.value
            readonly property real turn: App.reduced ? Math.abs(2 * card.p - 1) : 1
            property real room: 0
            readonly property alias logo: logo
            readonly property alias name: name
            readonly property alias about: about
            readonly property alias lit: more.opacity
            readonly property bool drawn: !!card.game.logo && logo.status === Image.Ready && !card.wrote
            readonly property int asked: Math.ceil(card.posterWidth * Theme.density / 80) * 80
            Image {
                id: logo
                asynchronous: true
                mipmap: true
                source: card.stops && card.game.logo ? "image://logo/" + encodeURIComponent(card.game.logo) : ""
                sourceSize: Qt.size(face.asked, 0) // the tile's, not its own
                readonly property real shape: implicitHeight > 0 ? implicitWidth / implicitHeight : 1
                // As much of the tile for each, whatever its shape.
                width: Math.min(Math.sqrt(parent.width * parent.height * 0.125 * shape), parent.width * 0.62, parent.height * 0.36 * shape)
                height: width / shape
                // A tall one draws in a little where the words leave it less room.
                transformOrigin: Item.BottomLeft
                scale: 1 - face.up * (1 - Math.min(1, (parent.height - 2 * face.edge - face.room) / Math.max(1, height)))
                x: face.edge
                y: parent.height - face.edge - height - face.room * face.up
                property real seen: face.drawn ? 1 : 0
                opacity: seen * face.turn
                Behavior on seen { NumberAnimation { duration: App.reduced ? 90 : 220; easing.type: Easing.OutQuad } }
            }
            Words {
                id: name
                visible: !card.game.logo || logo.status === Image.Error || card.wrote
                opacity: face.turn * card.ink
                x: face.edge
                y: parent.height - face.edge + 4 - height - face.room * face.up
                width: parent.width - 2 * face.edge
                text: card.game.title
                size: 34
                weight: Font.DemiBold
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                property int rows: 1 // not bound to it, or Qt takes the two for a loop
                onLineCountChanged: rows = lineCount
                lineHeight: rows > 1 ? 0.98 : 1
            }
            // The words come up from under the edge right behind the logo, so the two never meet.
            Item {
                id: more
                anchors.fill: parent
                clip: true
                visible: opacity > 0.001
                opacity: { const t = Math.max(0, Math.min(1, (card.p - 0.2) / 0.7)); return t * t * (3 - 2 * t); }
                Loader {
                    id: about
                    active: card.warm
                    onHeightChanged: face.room = height > 0 ? height + 14 : 0
                    x: face.edge
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: face.edge - 4 - (App.reduced ? 0 : face.room * (1 - face.up))
                    width: parent.width - 2 * face.edge
                    sourceComponent: Column {
                        spacing: 4
                        readonly property alias line: line
                        readonly property alias summary: summary
                        Words {
                            id: line
                            width: parent.width
                            text: card.running ? "Still running" : card.game.line
                            visible: text !== ""
                            size: Theme.detail
                            weight: Font.Medium
                            color: card.running ? Theme.primary : Theme.secondary
                        }
                        Summary { id: summary; width: parent.width; whole: card.game.summary; maximumLineCount: 3; color: Theme.primary }
                    }
                }
            }
        }
    }

    component Summary: Words {
        id: lines
        // Too long, it ends with the last sentence there is room for, unless that says too little.
        property string whole
        readonly property var sentences: whole.match(/[\s\S]+?[.!?]+(\s+|$)/g) ?? []
        property int sentencesLeft: 0
        function kept(n) { return sentences.slice(0, n).join("").trim(); }
        function fit() {
            const n = (sentencesLeft || sentences.length) - 1;
            if (truncated && n > 0 && kept(n).length >= 30 && !/\b(vs|mr|mrs|dr|st)\.$/i.test(kept(n))) sentencesLeft = n;
        }
        onWholeChanged: sentencesLeft = 0
        onTruncatedChanged: Qt.callLater(fit)
        onTextChanged: Qt.callLater(fit)
        text: sentencesLeft > 0 ? kept(sentencesLeft) : whole
        visible: text !== ""
        size: Theme.detail
        color: Theme.secondary
        wrapMode: Text.WordWrap
        lineHeight: 1.16
    }
}
