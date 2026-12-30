import QtQuick
import Kumori

// The stream's measurements, in the corner picked in Settings, the top right like GeForce NOW's own
// if none was: a line of three. With details the line grows first, and says the codec and the kind of
// colour as well. Then a card runs out of it like a drop: the rig the game is on, and what is not in the
// line. When something is bad enough to feel, its value turns amber, then red, and a third piece comes
// out of the card and says what it means. In a corner above they leave like water: switched off, all of
// it is sucked into that corner of the screen, and the card alone goes through the gap between the line
// and the screen's edge. In a corner below the order turns round, and they are poured out over the edge.
// They are one body of glass. It is drawn again with every one of the game's pictures, so it copies
// and covers only what is under it, and small.
// Anything may be asked for while it is still busy with something else. So what shows goes by the springs
// alone, and the flags only say where those go: each turns round from where it is, as fast as it goes. A
// spring is put somewhere at once only while nothing of what it moves can be seen. A card on its way out goes
// on, whatever comes in meanwhile, and turns round only if it is wanted again itself.
Item {
    id: stats
    property Item source    // the game
    property bool shown: false
    property real indent: 0 // what lies over the left of the game
    readonly property var s: App.player.stats
    readonly property string kind: App.settings.stats
    readonly property bool low: App.settings.statsCorner.indexOf("bottom") === 0
    readonly property bool leftward: App.settings.statsCorner.indexOf("Left") > 0
    readonly property int latency: s.rttMs > 80 ? 2 : s.rttMs > 40 ? 1 : 0
    readonly property int loss: s.lossPct > 2 ? 2 : s.lossPct > 0.5 ? 1 : 0
    readonly property int slow: App.player.shortfall !== "" ? 1 : 0
    readonly property int decode: s.decodeMs > 16 ? 2 : s.decodeMs > 8 ? 1 : 0
    readonly property string trouble: App.player.shortfall !== "" ? App.player.shortfall
        : loss > 0 ? "Parts of the picture are getting lost on the way, so it may break up"
        : latency > 0 ? "It takes a while for your presses to reach the game"
        : decode > 0 ? "This computer is slow to unpack the picture" : ""
    readonly property int worst: App.player.shortfall !== "" ? 1 : Math.max(loss, latency, decode)
    readonly property string lost: s.lossPct >= 0 && s.lossPct < 0.05 ? "0%" : n(s.lossPct, 1, "%")
    readonly property color soft: "#d2d2d2" // the game under it may be white
    anchors.fill: parent
    Accessible.ignored: true

    function ink(level) { return level === 2 ? "#ff8f87" : level === 1 ? "#ffc74d" : Theme.primary; }
    function n(v, digits, unit) { return v < 0 ? "\u2013" : Number(v).toLocaleString(Qt.locale(), "f", digits) + (unit ?? ""); }
    function clamp(v) { return Math.max(0, Math.min(1, v)); }
    function between(a, b, t) { return a + (b - a) * t; }

    readonly property bool on: shown && kind !== "off"
    readonly property bool up: plate.active
    readonly property real gap: 12
    readonly property real thick: 48        // of the line
    property size compact: Qt.size(250, 48)
    property real extras: 160               // what the line says more when it is long
    property real listHeight: 260
    property real wordsHeight: 92
    readonly property real wide: Math.max(476, compact.width + extras)
    // How deep each lies, from the line's own outer edge. The edge of the screen is `brink` before that.
    readonly property real brink: 28
    readonly property real cardAt: thick + gap
    readonly property real cardEnd: cardAt + listHeight
    readonly property real noteAt: cardEnd + gap
    readonly property real depth: noteAt + wordsHeight
    readonly property real broad: wide
    // Room enough for all of it in its corner, or nothing while it is on its way to another.
    readonly property rect room: {
        if (across.moving || down.moving) return Qt.rect(0, 0, 0, 0);
        const w = Math.max(28, leftward ? indent + 12 : 28) + broad + 40, h = 28 + depth + 60;
        return Qt.rect(leftward ? 0 : width - w, low ? height - h : 0, w, h);
    }

    // The line comes in, then grows, and then the card drops out of it. From the top of the screen to the
    // foot, or up again, the line goes without it.
    readonly property bool gliding: Math.abs(down.value - down.to) > 0.02
    readonly property bool more: on && kind === "detailed" && come.value > 0.7 && !gliding
    property bool long: false // on its way out over the edge it stays as it was
    onMoreChanged: sort()
    onOnChanged: sort()
    Spring { id: come; to: stats.on || stats.sunk ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.46 : card_.poured ? 0.46 : 0.34; damping: to && !App.reduced ? 0.82 : 1; onValueChanged: if (!stats.on && !stats.sunk && value < 0.01) { stats.long = false; stretch.snap(0); } }
    Spring { id: stretch; to: stats.long ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.5 : 0.52; damping: to && !App.reduced ? 0.72 : 0.92 }

    // The card, by where its two edges are and how wide it is, so that it can turn round wherever it has
    // got to. Out: its far edge goes first, and the near one lets go of the line after it. Away: the near
    // one leads over the edge of the screen, and the far one holds on until it is drawn thin, then follows.
    readonly property bool drops: more && stretch.value > 0.93
    property bool open: false
    onDropsChanged: sort()
    // Above, what leaves stays as it lies and is drained, so that turning round halfway it all comes back.
    readonly property bool drains: !low && !App.reduced && !gliding
    property bool sunk: false   // all of it, into the corner
    property bool going: false  // the card and what hangs on it, whatever the line does
    property bool slipped: false // the card and what hangs on it, through the gap
    property bool back: false    // the card, into the line again
    readonly property bool inside: gliding || back
    readonly property bool still: open && !sunk && !going && !slipped
    function sort() {
        if (!on) {
            if (drains && come.value > 0.4) { going = going || card_.poured; sunk = true; } else if (!sunk) shut();
            return;
        }
        sunk = false;
        long = more;
        if (drops) {
            if (!open && !card_.poured && !note_.poured) { note_.out = false; head.snap(9); tail.snap(39); girth.snap(96); sure.snap(1); gulp.push(App.reduced ? 0 : -60); }
            going = slipped = back = false;
            if (!open) hold();
            open = true;
        } else if (open && more) going = slipped = false; // wanted again before it was gone
        else if (going) return;
        else if (open && drains && head.value > cardAt - 4) slipped = true;
        else if (!slipped) { back = back || open && drains; shut(); } // it still hangs on the line, and is drawn up into it
    }
    function shut() {
        if (landed) sure.snap(0); // its words can all be read, and may go as the line gets to them
        open = false;
    }
    // The glass swings a little as it lands. Its words do not swing with it: they come where they will stay.
    // Wanted again while they can still be read, they go there softly from where they have got to.
    property bool holds: false
    readonly property bool landed: !head.moving && !tail.moving && !girth.moving && !offX.moving && !offY.moving && !offWide.moving
    function hold() {
        const at = plate.item && read.value > 0.01 ? plate.item.astray() : Qt.rect(0, 0, 0, 0);
        offX.snap(at.x); offY.snap(at.y); offWide.snap(at.width);
        offX.to = 0; offY.to = 0; offWide.to = 0;
        if (at.width !== 0 || at.y !== 0) offY.push(low ? -tail.speed : head.speed);
        holds = true;
    }
    Spring { id: offX; response: 0.36; damping: 1; near: 0.02 }
    Spring { id: offY; response: 0.36; damping: 1; near: 0.02 }
    Spring { id: offWide; response: 0.36; damping: 1; near: 0.02 }
    onLandedChanged: if (landed) holds = false
    onOpenChanged: if (!open) holds = false
    // Gone, and as if it had never been out: all of it, or the card alone, while the line may still be on its way.
    function dry() {
        if (sunk) { sunk = false; come.snap(0); stretch.snap(0); long = false; }
        suck.snap(0);
        dried();
    }
    function dried() {
        going = slipped = back = false;
        slide.snap(0); swallow.snap(0);
        told = false;
        shut();
        note_.out = false;
        head.snap(-330); tail.snap(-brink - 130); girth.snap(0.34 * wide); // where they rest while there is none
        noteHead.snap(-230); noteTail.snap(-brink - 130); noteGirth.snap(0.44 * wide);
        read.snap(0); noteRead.snap(0);
    }
    Spring { id: suck; to: stats.sunk ? 1.1 : 0; response: to ? 0.84 : 0.5; damping: 1; onValueChanged: if (stats.sunk && value > 1) stats.dry() }
    Spring { id: swallow; to: stats.going ? 1.1 : 0; response: to ? 0.84 : 0.5; damping: 1; onValueChanged: if (stats.going && value > 1) stats.dried() }
    Spring { id: slide; to: stats.slipped ? 1.1 : 0; response: to ? 0.84 : 0.5; damping: 1; onValueChanged: if (stats.slipped && value > 1) stats.dried() }
    function ease(v) { const t = clamp(v); return t * t * (3 - 2 * t); }
    QtObject { id: card_; readonly property bool poured: stats.open || tail.value > -stats.brink - 2 && (head.moving || tail.moving) } // there is a card, or some of it
    Spring { id: head; to: stats.open ? stats.cardAt : stats.inside ? 9 : -330; response: App.reduced ? 0.09 : stats.open ? 0.72 : 0.68; damping: stats.open && !App.reduced ? 0.76 : 1; near: 0.05 }
    readonly property bool lets: head.value < -40 // go of where it was
    Spring { id: tail; to: stats.open ? stats.cardEnd : stats.inside ? 39 : stats.lets ? -stats.brink - 130 : stats.cardEnd - 16; response: App.reduced ? 0.09 : stats.open ? 0.62 : 0.72; damping: stats.open && !App.reduced ? 0.66 : 1; near: 0.05 }
    Spring { id: girth; to: stats.open ? stats.wide : stats.inside ? 96 : 0.34 * stats.wide; response: App.reduced ? 0.09 : stats.open ? 0.66 : 0.8; damping: stats.open && !App.reduced ? 0.7 : 1; near: 0.05 }
    // Its words come once there is room for them, and are not gone at a stroke.
    Spring { id: read; to: stats.still && tail.value > stats.cardEnd * 0.86 && girth.value > stats.wide * 0.9 ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.4 : 0.3; damping: 1 }
    // Whether they stay however close the line is, as while the card comes out of it.
    Spring { id: sure; to: stats.open ? 1 : 0; response: 0.3; damping: 1 }
    // The line gives a little as a drop leaves it.
    Spring { id: gulp; to: 0; response: 0.44; damping: 0.5; near: 0.02 }

    // What is wrong stays up for a while after it is over, or a value on the edge would have it come and go.
    property string said
    property int bad: 0
    property bool wrong: false
    onTroubleChanged: hear()
    onWorstChanged: hear()
    function hear() {
        if (trouble !== "") { said = trouble; bad = Math.max(1, worst); wrong = true; calm.stop(); }
        else calm.restart();
    }
    Timer { id: calm; interval: 4000; onTriggered: stats.wrong = false }
    // The same out of the card, and back into it once all is well. With the card, it leaves after it.
    readonly property bool warns: still && wrong && read.value > 0.5
    property bool told: false
    onWarnsChanged: warn()
    onStillChanged: warn()
    onWrongChanged: warn()
    function warn() {
        if (sunk || going || slipped) return; // it goes with the card
        if (warns && !note_.poured) { noteHead.snap(cardEnd - 58); noteTail.snap(cardEnd - 22); noteGirth.snap(120); note_.out = true; }
        told = warns || told && still && wrong; // and comes back with it
    }
    QtObject {
        id: note_
        property bool out: false // or its springs only follow the card, unseen
        readonly property bool poured: stats.told || out && noteTail.value > -stats.brink - 2 && (noteHead.moving || noteTail.moving)
    }
    Spring { id: noteHead; to: stats.told ? stats.noteAt : stats.open ? stats.cardEnd - 58 : stats.inside ? 9 : -230; response: App.reduced ? 0.09 : stats.told ? 0.7 : stats.open ? 0.42 : 0.72; damping: stats.told && !App.reduced ? 0.76 : 1; near: 0.05 }
    Spring { id: noteTail; to: stats.told ? stats.depth : stats.open ? stats.cardEnd - 22 : stats.inside ? 39 : stats.lets ? -stats.brink - 130 : stats.depth - 8; response: App.reduced ? 0.09 : stats.told ? 0.6 : stats.open ? 0.54 : 0.8; damping: stats.told && !App.reduced ? 0.68 : 1; near: 0.05; onMovingChanged: if (!moving && !stats.told) note_.out = false }
    Spring { id: noteGirth; to: stats.told ? stats.wide : stats.open ? 120 : 0.44 * stats.wide; response: App.reduced ? 0.09 : stats.told ? 0.62 : 0.6; damping: stats.told && !App.reduced ? 0.7 : 1; near: 0.05 }
    Spring { id: noteRead; to: stats.told && stats.still && noteTail.value > stats.noteAt + 0.8 * stats.wordsHeight && noteGirth.value > stats.wide * 0.88 ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.36 : 0.28; damping: 1 }

    // To another corner it glides.
    Spring { id: across; to: stats.leftward ? 0 : 1; response: 0.5; damping: 0.86 }
    Spring { id: down; to: stats.low ? 1 : 0; response: 0.5; damping: 0.86 }
    Component.onCompleted: { hear(); if (!open) dry(); } // or the card would leave as the stream starts, without having come

    Loader {
        id: plate
        active: come.value > 0.004 || card_.poured || note_.poured
        width: stats.broad
        height: stats.depth
        x: stats.between(Math.max(28, stats.indent + 12), stats.width - width - 28, across.value)
        y: stats.between(stats.brink, stats.height - height - stats.brink, down.value)
        opacity: App.reduced ? stats.clamp(come.value) : 1
        sourceComponent: Item {
            id: body
            // A piece this deep, this thick and this wide, as it lies in this corner.
            function lay(deep, thick, wide) { return Qt.rect(stats.between(0, width - wide, across.value), stats.between(deep, height - deep - thick, down.value), wide, thick); }
            // One that runs. Drawn out it is thinner, as there is no more of it than before.
            function run(near, far, girth, thick) {
                const t = Math.max(24, far - near), w = girth * Math.sqrt(Math.min(1, thick / t)), r = lay(near, t, stats.wide);
                return Qt.rect(r.x + (r.width - w) / 2, r.y, w, r.height);
            }
            readonly property real lineAt: App.reduced ? 0 : -(1 - come.value) * (stats.thick + stats.brink + 32)
            readonly property rect home: lay(lineAt, stats.thick, stats.between(stats.compact.width, stats.wide, stretch.value))
            readonly property rect line: { const g = gulp.value; return Qt.rect(home.x - g + (stats.leftward ? give : 0), home.y - g * 0.55, home.width + 2 * g - give, home.height + 1.1 * g); }
            // It makes a little room for what squeezes past.
            readonly property real give: 5 * Math.sin(Math.PI * stats.clamp(1.15 * body.slips))
            readonly property bool carded: App.reduced ? stats.open : card_.poured
            readonly property bool noted: App.reduced ? stats.told : note_.poured
            readonly property bool busy: suck.moving || swallow.moving || slide.moving || come.moving || stretch.moving || carded && (head.moving || tail.moving || girth.moving) || noted && (noteHead.moving || noteTail.moving || noteGirth.moving)
            readonly property rect card: App.reduced ? lay(stats.cardAt, stats.listHeight, stats.wide) : run(head.value, tail.value, girth.value, stats.listHeight)
            // How far its words are from where the card would carry them. Let go of early, they go on with it from there.
            property point last: Qt.point(0, 0)
            readonly property rect place: lay(stats.cardAt, stats.listHeight, stats.wide)
            property real lastWide: 0
            readonly property point stay: App.reduced ? Qt.point(0, 0) : stats.holds ? Qt.point(place.x - card.x + offX.value, place.y - card.y + offY.value) : stats.landed ? Qt.point(0, 0) : last
            onStayChanged: if (stats.holds) { last = stay; lastWide = stats.wide + offWide.value - card.width; }
            readonly property real span: stats.holds ? stats.wide - 56 + offWide.value : Math.max(280, card.width - 56 + (stats.landed ? 0 : lastWide))
            function astray() { return Qt.rect(card.x + stay.x - place.x, card.y + stay.y - place.y, span - stats.wide + 56, 0); }
            readonly property rect note: App.reduced ? lay(stats.noteAt, stats.wordsHeight, stats.wide) : run(noteHead.value, noteTail.value, noteGirth.value, stats.wordsHeight)
            // What the glass covers and copies: one size while anything in it moves.
            readonly property rect used: {
                const m = suck.moving || swallow.moving || slide.moving ? 32 : 26, r = (carded || noted) && busy || noted ? lay(-stats.brink, stats.depth + stats.brink, width) : carded ? lay(0, stats.cardEnd, width)
                    : busy ? lay(-stats.brink, stats.thick + stats.brink, width) : lay(0, stats.thick, home.width);
                return Qt.rect(r.x - m, r.y - m, r.width + 2 * m, r.height + 2 * m);
            }
            // Into the corner, from the middle of all there is.
            readonly property point nook: Qt.point(stats.leftward ? -stats.brink : width + stats.brink, -stats.brink)
            readonly property vector4d draw: { // the way to the middle, and how far it is to the far end
                const w = stats.between(home.width, Math.max(home.width, stats.wide), cards) + stats.brink, h = deep.value + stats.brink;
                const x = (w + stats.brink) / 2, y = (h + stats.brink) / 2, l = Math.hypot(x, y), far = (w * x + h * y) / l;
                return Qt.vector4d((stats.leftward ? x : -x) / l, y / l, far, 0);
            }
            function gone(part) { return (draw.z + 30) * Math.pow(stats.clamp((part - 0.06) / 0.94), 1.5); }
            // How deep all of it is. A piece can come or go while the rest is being drained, which may not shake that.
            Spring { id: deep; to: body.noted ? stats.depth : body.carded ? stats.cardEnd : stats.thick; response: 0.3; damping: 1; near: 0.05; onToChanged: if (suck.value === 0 && swallow.value === 0 && slide.value === 0) snap(to) }
            readonly property real cards: stats.clamp((deep.value - stats.thick) / (stats.cardEnd - stats.thick)) // whether there is a card in it
            // Words are gone at once, and only then does the glass give way under where they were.
            readonly property real told: stats.clamp(1 - Math.sqrt(Math.max(swallow.value, slide.value) / 0.07))
            readonly property real sinks: Math.max(0, (suck.value - 0.07) / 0.93)
            readonly property real swallows: Math.max(0, (swallow.value - 0.07) / 0.93) // of the card
            readonly property real apart: cards * stats.clamp(12 * Math.abs(swallows - sinks)) // from the line
            readonly property real slips: Math.max(0, (slide.value - 0.07) / 0.93)
            readonly property real runs: stats.ease(Math.max(body.swallows, body.slips) / 0.45) // it turns into a drop
            // Its far end gives way first, so that nothing trails behind as a splinter.
            function drawn(r, part, deeper) { const by = r.width * stats.clamp(part); return Qt.rect(stats.leftward ? r.x : r.x + by, r.y, r.width - by, r.height + deeper); }
            readonly property real slot: stats.brink / 2 // the middle of the gap
            readonly property real mouth: stats.thick + 2
            readonly property real drop: Math.max(stats.cardEnd, deep.value) - mouth
            function piece(r) { return Qt.vector4d(r.x - used.x, r.y - used.y, r.width, r.height); }
            // The last piece over the edge lets go of a line that is itself on its way, or that would twitch as it is gone.
            readonly property real holdsOn: stats.between(1, stats.clamp((noteTail.value + stats.brink + 2) / 24), stats.clamp(8 - 8 * come.value))
            // How far it runs together with what it comes from: not yet while it is inside, and no more once it is off.
            function neck(from, far, apart) { return App.reduced ? 0 : 54 * stats.clamp((far - from) / 46) * stats.clamp(1.5 - 1.5 * apart); }

            function round(girth) { return App.reduced ? 0 : 64 * stats.clamp(1.3 - 1.3 * girth / stats.wide); }
            // Going over the edge of the screen it clings to it a little, as if there were more of it out there.
            readonly property bool clings: carded && !noted && !App.reduced && head.value < -stats.brink
            readonly property rect beyond: { const r = run(-stats.brink - 60, -stats.brink - 4, girth.value * 1.1, 999); return r; }
            // Words are gone by the time they get to the line, or they would run through its own.
            function clear(y, h) { return App.reduced ? 1 : stats.between(stats.clamp((stats.low ? home.y - card.y - y - h : card.y + y - home.y - home.height) / 34 + 0.2) * roomy(card, 0.75), 1, sure.value); }
            // Nor are they cut as it draws in.
            function roomy(r, least) { return stats.clamp((r.width / stats.wide - least) / 0.14); }

            Behind {
                id: behind
                page: stats.source
                detail: 0.3
                levels: false
                // Past its edge, where the blur has nothing to go by, but not past the screen's, where there is only black.
                area: {
                    const x = Math.max(0, plate.x + body.used.x), y = Math.max(0, plate.y + body.used.y);
                    return Qt.rect(x, y, Math.max(16, Math.min(stats.width, plate.x + body.used.x + body.used.width) - x), Math.max(16, Math.min(stats.height, plate.y + body.used.y + body.used.height) - y));
                }
            }
            InStep { of: behind }
            Glass {
                x: body.used.x; y: body.used.y
                width: body.used.width; height: body.used.height
                under: behind.clear
                over: behind.frost
                liquid: true
                shade: "#0e0e10"
                tint: under ? 0.44 : 0.9
                most: 0.27
                rim: 1.1
                reach: 24
                radius: 24
                corners: Qt.point(32 + body.round(girth.value) + 96 * body.runs, 28 + body.round(noteGirth.value) + 40 * body.runs) // rounder while there is less of it
                shapeA: body.piece(body.drawn(body.line, 0.34 * body.sinks * body.cards, 28 * stats.clamp(2 * body.sinks) * body.cards))
                shapeB: body.carded ? body.piece(body.drawn(body.card, 0.5 * body.slips, 0)) : Qt.vector4d(0, 0, 0, 0)
                shapeC: body.noted ? body.piece(body.drawn(body.note, 0.6 * body.slips, 0)) : body.clings ? body.piece(body.beyond) : Qt.vector4d(0, 0, 0, 0)
                sinkAt: Qt.vector4d(body.nook.x - body.used.x, body.nook.y - body.used.y, body.draw.x, body.draw.y)
                sink: Qt.vector4d(stats.ease(body.sinks / 0.4), body.gone(body.sinks), 0.9 * body.draw.z, stats.between(0.13, 0.05, body.cards))
                sunk: Qt.vector3d(stats.ease(body.swallows / 0.4), body.gone(body.swallows), body.apart)
                slitAt: Qt.vector4d((stats.leftward ? -body.slot : body.width + body.slot) - body.used.x, body.mouth - body.used.y, 0, 1)
                slit: Qt.vector4d(stats.ease(body.slips / 0.34), (body.drop + 60) * Math.pow(stats.clamp((body.slips - 0.27) / 0.73), 1.25), 0.8 * body.drop, 18 / stats.wide)
                aside: (stats.leftward ? -1 : 1) * (body.width / 2 + body.slot)
                melt: Qt.point(Math.max(60 * stats.ease(body.sinks / 0.45), body.neck(39, tail.value, (head.value - 9) / (stats.cardAt - 9))),
                               Math.max(60 * body.runs, body.clings ? 46 * stats.clamp((-stats.brink - head.value) / 60) * stats.clamp((tail.value + stats.brink) / 50)
                                   : body.neck(tail.value, noteTail.value, (noteHead.value - tail.value + 58) / (58 + stats.gap)) * body.holdsOn))
            }

            // ---- The line ----
            Item {
                x: body.home.x; y: body.home.y; width: body.home.width; height: body.home.height
                opacity: (App.reduced ? 1 : stats.clamp(come.value * 2 - 0.9)) * stats.clamp(1 - Math.sqrt(Math.max(0, suck.value) / 0.07))
                readonly property real inset: 12 * stretch.value // long, it begins where the card's words do
                Words { id: rate; x: parent.inset + 58 - width; anchors.verticalCenter: parent.verticalCenter; text: stats.n(stats.s.fps, 0); size: 22; weight: Font.Bold; color: stats.ink(stats.slow); Behavior on color { ColorAnimation { duration: 260 } } font.features: ({ "tnum": 1 }) }
                Words { x: parent.inset + 63; anchors.baseline: rate.baseline; text: "fps"; size: 18; weight: Font.Medium; color: stats.soft }
                // As it grows they move apart, until they fill it evenly with the one more there is then.
                readonly property real apart: Math.max(0, (width - 28 - about.width - 20 - (inset + 112) - figures.close) / 3) * stats.clamp(stretch.value)
                Row {
                    id: figures
                    readonly property real close: ping.width + drops_.width + 20
                    x: parent.inset + 112 + parent.apart
                    height: parent.height
                    spacing: 20 + parent.apart
                    onCloseChanged: stats.compact = Qt.size(132 + Math.ceil(close), stats.thick)
                    Component.onCompleted: stats.compact = Qt.size(132 + Math.ceil(close), stats.thick)
                    Metric { id: ping; room: 26; value: stats.n(stats.s.rttMs, 0); unit: "ms"; level: stats.latency }
                    Metric { id: drops_; room: 38; value: stats.lost; unit: "loss"; level: stats.loss }
                }
                // How the picture comes: only once the line is long.
                Metric {
                    id: about
                    x: parent.width - 28 - width
                    visible: opacity > 0.004
                    opacity: stats.clamp(3 * stretch.value - 2)
                    value: stats.s.codec
                    unit: stats.s.width > 0 ? stats.s.hdr ? "HDR10" : "SDR" : ""
                    onWidthChanged: stats.extras = Math.ceil(width) + 56
                    Component.onCompleted: stats.extras = Math.ceil(width) + 56
                }
            }

            // ---- The card ----
            Item {
                x: body.card.x; y: body.card.y; width: body.card.width; height: body.card.height
                visible: body.carded
                opacity: body.told
                clip: body.busy
                Column {
                    id: all
                    function part(turn) { return stats.clamp(1.6 * read.value - 0.1 * turn); } // one after another
                    function clear(at, tall) { return body.clear(y + at, tall); }
                    x: 28 + body.stay.x
                    y: 24 + body.stay.y
                    width: body.span
                    onHeightChanged: stats.listHeight = Math.ceil(height) + 48
                    Component.onCompleted: stats.listHeight = Math.ceil(height) + 48
                    RigName { width: parent.width; name: App.player.rig || "GeForce NOW"; on: read.value > 0.05; opacity: all.part(0) * body.clear(all.y, height) }
                    Fact { turn: 1; name: "Resolution"; value: stats.s.width > 0 ? stats.s.width + " \u00d7 " + stats.s.height : "\u2013" }
                    Fact { turn: 1; name: "Bitrate"; value: stats.n(stats.s.mbps, 0, " Mbps") }
                    Item { width: 1; height: 14 }
                    Fact { turn: 2; name: "Local Delay"; value: stats.n(stats.s.ageMs, 1, " ms") } // from a picture's first packet to its drawing
                    Fact { turn: 2; name: "Decoding"; value: stats.n(stats.s.decodeMs, 1, " ms"); level: stats.decode }
                    Fact { turn: 3; name: "Jitter"; value: stats.n(stats.s.jitterMs, 1, " ms") }
                    Fact { turn: 3; name: "Packets Lost"; value: Number(stats.s.lost).toLocaleString(Qt.locale(), "f", 0) }
                    Item { visible: App.player.dlss.length > 0; width: 1; height: 14 }
                    Repeater {
                        model: App.player.dlss.length
                        Fact { required property int index; readonly property var about: App.player.dlss[index] ?? ({}); turn: 4 + index; name: about.name ?? ""; value: about.value ?? "" }
                    }
                }
            }

            // ---- What is wrong ----
            Item {
                x: body.note.x; y: body.note.y; width: body.note.width; height: body.note.height
                visible: body.noted
                opacity: body.told
                clip: body.busy
                Item {
                    width: stats.wide
                    height: stats.wordsHeight
                    x: (parent.width - width) / 2
                    opacity: noteRead.value * (App.reduced ? 1 : body.roomy(body.note, 0.84))
                    Icon { x: 26; anchors.verticalCenter: parent.verticalCenter; name: "warning"; size: 34; color: stats.ink(stats.bad) }
                    Words {
                        id: words
                        readonly property real space: stats.wide - x - 28
                        x: 78
                        anchors.verticalCenter: parent.verticalCenter
                        // Lines of about one length, never a last one of a single word.
                        width: implicitWidth <= space ? space : Math.min(space, 1.14 * implicitWidth / Math.ceil(implicitWidth / space))
                        text: stats.said
                        size: 21
                        weight: Font.Medium
                        wrapMode: Text.WordWrap
                        lineHeight: 1.12
                        onHeightChanged: stats.wordsHeight = Math.ceil(height) + 44
                        Component.onCompleted: stats.wordsHeight = Math.ceil(height) + 44
                    }
                }
            }
        }
    }

    // As wide as it gets, so that nothing beside it shifts as it counts.
    component Metric: Row {
        id: metric
        property real room
        property string value
        property string unit
        property int level: 0
        spacing: 5
        anchors.verticalCenter: parent.verticalCenter
        Words { id: big; width: Math.max(metric.room, implicitWidth); horizontalAlignment: Text.AlignRight; text: metric.value; size: 22; weight: Font.Bold; color: stats.ink(metric.level); Behavior on color { ColorAnimation { duration: 260 } } font.features: ({ "tnum": 1 }) }
        Words { anchors.baseline: big.baseline; text: metric.unit; size: 18; weight: Font.Medium; color: stats.soft }
    }
    component Fact: Item {
        id: fact
        property int turn
        property string name
        property string value
        property int level: 0
        width: parent.width
        height: 34
        opacity: parent.part(turn) * parent.clear(y, height)
        transform: Translate { y: App.reduced ? 0 : (stats.low ? 12 : -12) * (1 - fact.opacity) }
        Words { id: called; anchors.verticalCenter: parent.verticalCenter; text: fact.name; size: 21; weight: Font.Medium; color: stats.soft }
        Words { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, parent.width - called.width - 20); text: fact.value; size: 21; weight: Font.DemiBold; color: stats.ink(fact.level); elide: Text.ElideRight; font.features: ({ "tnum": 1 }) }
    }
}
