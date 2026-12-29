import QtQuick
import QtQuick.Effects
import Kumori

// A game's page. Its words are already inside the picture as it leaves the tile, and ride out
// with it; going back runs the same thing in reverse.
Item {
    id: page

    property var game
    property GameMotion motion
    property GameStage stage
    readonly property bool running: App.model.running.length > 0 && App.model.isRunning(game)
    readonly property var mode: { App.settings.lines; App.settings.fps; running; return App.player.modeFor(game); }
    readonly property bool hasShots: game.screenshots.length > 0
    readonly property int infoSection: hasShots ? 1 : 0
    readonly property real wide: Theme.w - 2 * Theme.safeX
    // As many whole screenshots as fit between the safe edges, as far apart as the games' tiles. What
    // is under them stands on the same columns.
    readonly property real shotGap: 36
    readonly property int shotColumns: Math.max(3, Math.round((wide + shotGap) / 620))
    readonly property real column: (wide - shotGap * (shotColumns - 1)) / shotColumns
    readonly property real pitch: column + shotGap
    property bool leaving: false
    property bool choosing: false // another store, and not another game

    // Opened from Home's banner, the page starts as the banner: its name, the line under it and
    // Play lie exactly where they were, and grow into their places from there.
    property var start: null
    readonly property bool fromBanner: start !== null && motion.sinks && !App.reduced
    readonly property real g: motion.grow
    // How large the name is there. Fitting it to its width rounds its size, on both sides, so this
    // goes by what came out; and by where its letters stand, not the box around them.
    readonly property real least: start && start.size ? start.size / title.fontInfo.pixelSize : 0.76
    readonly property real ty0: !fromBanner ? 0 : start.base ? start.y + start.base - least * (first.y + name.y + title.baselineOffset) : start.y - least * (first.y + name.y)
    readonly property real ks: fromBanner ? least + (1 - least) * g : 1
    readonly property real tx: fromBanner ? (start.x - least * first.x) * (1 - g) : 0
    readonly property real ty: ty0 * (1 - g)
    // Home's line of genres is a little larger than this one would be there, and a little higher.
    readonly property real lineScale: fromBanner ? 1 + (Theme.detail / (least * genres.size) - 1) * (1 - g) : 1
    readonly property real lineShift: fromBanner ? (((start.line || start.y + least * name.height + Theme.medium) - ty0) / least - first.y - tags.y - genres.y) * (1 - g) : 0

    // Opened from a tile, its name and the line under it are the page's own. They set out from where they
    // stand on the tile and grow into their places, and the rest of the words comes once there is room.
    readonly property var lent: stage.fromTile && !App.reduced ? stage.lent : null
    readonly property real rest: lent ? motion.sinkWords : 1
    readonly property bool sameLine: lent !== null && lent.line !== null && lent.line.text === genres.text
    // How far the last line of the page's name lies under its first, and how high its letters are.
    readonly property real deep: (title.lineCount - 1) * title.contentHeight / title.lineCount
    readonly property real high: 0.73 * title.fontInfo.pixelSize
    // From a point on the tile to one on the page, both where a line's letters begin. `size` is how large
    // the page's letters are on the tile; `grown` how much larger the tile's have become since.
    function way(x, y, size, toX, toY, hang) {
        const t = stage.tile, s = t.width / lent.width * (1 + 0.1 * motion.tileCatch);
        const fromX = t.x + t.width / 2 + (x - lent.width / 2) * s, fromY = t.y + t.height / 2 + (y - t.height / t.width * lent.width / 2) * s;
        const on = { x: fromX + (toX - fromX) * g, y: fromY + (toY - fromY) * g, size: size * s + (1 - size * s) * g };
        // And seen from inside the picture's frame, which carries the page's words already.
        const k = stage.k;
        return { x: on.x, y: on.y + hang * k, size: on.size, grown: on.size / size,
            inX: (on.x - stage.at.x) / k - toX, inY: (on.y - stage.at.y - stage.at.height) / k + Theme.h - toY, inSize: on.size / k };
    }
    readonly property var nameWay: {
        if (!lent) return null;
        const y = first.y + name.y + title.baselineOffset, hang = motion.links[GameMotion.Title].dy;
        if (lent.logo) {
            // The name takes the logo's left edge and foot, and its width where that is a size for a name.
            const l = lent.logo, own = 34 / title.fontInfo.pixelSize, size = Math.max(own, Math.min(1.45 * own, l.width / title.contentWidth));
            return way(l.x, l.y + l.height - deep * size, size, first.x, y, hang);
        }
        const n = lent.name;
        return way(n.x, n.y + n.base, alike ? written.head / title.head : 34 / title.fontInfo.pixelSize, first.x, y, hang);
    }
    readonly property var lineWay: sameLine ? way(lent.line.x, lent.line.y + lent.line.base, lent.line.drawn / genres.contentWidth,
        first.x, first.y + tags.y + genres.y + genres.baselineOffset, motion.links[GameMotion.Genres].dy) : null
    readonly property color lineColor: sameLine ? Theme.mix(lent.line.color, Theme.secondary, fade(motion.handover)) : Theme.secondary
    // The tile's description keeps its place under the line above it.
    readonly property var aboutWay: {
        if (!lent || !lent.about) return null;
        const about = lent.about.y + lent.about.base, l = lent.logo;
        if (lineWay) return below(lineWay, about - lent.line.y - lent.line.base);
        return l ? below(nameWay, about - l.y - l.height, -nameWay.size * deep) : below(nameWay, about - lent.name.y - lent.name.base);
    }
    // With no description between them, the buttons keep clear of the line of genres, which is larger than
    // its frame until the page is there.
    readonly property real clear: lineWay && !game.summary ? Math.max(0, lineWay.inY + 14 * (lineWay.inSize - 1)) : 0
    function below(on, far, up = 0) { return { x: on.x, y: on.y - up + far * on.grown, size: on.size, grown: on.grown }; }
    // Only one name is ever drawn. Two that lie over each other look doubled, since the tile's letters are
    // lighter and stand a little wider. One takes the other's place between two frames (`own`), at the same
    // size and while it goes fastest. A logo is another shape, and melts into the name (`Melt.qml`).
    readonly property bool alike: lent !== null && !lent.logo && written.lineCount === title.lineCount && title.head > 0
        && Math.abs(written.head / 34 / (title.head / title.fontInfo.pixelSize) - 1) < 0.08
    readonly property bool own: motion.handover >= 0.5
    function fade(v) { const t = Math.max(0, Math.min(1, v)); return t * t * (3 - 2 * t); }

    function late(from, over) { if (!fromBanner) return rest; const t = Math.max(0, Math.min(1, (g - from) / over)); return t * t * (3 - 2 * t); }

    // Takes the page's words from their place in the picture to where they are on their way.
    component Carried: Matrix4x4 {
        property var way: null
        property real base
        matrix: !way ? Qt.matrix4x4() : Qt.matrix4x4(way.inSize, 0, 0, way.inX, 0, way.inSize, 0, way.inY + base * (1 - way.inSize), 0, 0, 1, 0, 0, 0, 0, 1)
    }
    // Drawn out along the row while it goes, as a drop would be.
    component Drawn: Scale {
        property Item item
        property real pull
        origin.x: item.width / 2
        origin.y: item.height / 2
        xScale: 1 + pull
        yScale: 1 - 0.6 * pull
    }

    signal back()

    function begin() {
        leaving = false;
        scroller.jump(0);
        shots.current = shots.lead = 0;
        along.snap(0);
        findBanner();
        motion.open(Nav.held, start ? Qt.rect(0, 0, Theme.w, Theme.h) : stage.tile, hasShots ? [game.screenshots.length, 3] : [3]);
        Nav.push(page);
        play.forceActiveFocus();
    }
    Component.onDestruction: Nav.pop(page)

    function findBanner() {
        start = Nav.held.indexOf("hero|") === 0 && Nav.banner ? Nav.banner.frames(Nav.held.slice(5)) : null;
        stage.shift = start ? start.scroll : 0;
    }
    function leave() {
        if (leaving) return;
        if (scroller.to > 1 && !App.mouse) { // first back up to the buttons
            scroller.scrollTo(0, 0.55);
            play.forceActiveFocus();
            return;
        }
        leaving = true;
        going.forceActiveFocus(); // the light in Play goes out on the way, not when Home takes over
        if (scroller.to > 0 || scroller.at > 0) { scroller.scrollTo(0, 0.22); motion.focusSection(-1); }
        if (motion.sinks) findBanner();
        const t = Nav.held && !motion.sinks ? Nav.tile(Nav.held) : null;
        const seen = t && t.y + t.height > 0 && t.y < Theme.h; // any of it: it set off from there too
        if (!App.reduced && (motion.sinks ? start !== null : seen)) {
            if (seen) { stage.tile = t; stage.card = Nav.tiles[Nav.held]; stage.lent = stage.card.lend(); }
            motion.close();
        } else {
            motion.fadeOut();
        }
    }
    // Pressed while the page is still on its way out: it grows straight back from where it is.
    function turnBack() {
        if (!leaving) return false;
        leaving = false;
        motion.reopen();
        play.forceActiveFocus();
        return true;
    }

    Item {
        id: going
        Keys.onPressed: e => {
            if (e.key !== Qt.Key_Return && e.key !== Qt.Key_Enter && e.key !== Qt.Key_Space && e.key !== Qt.Key_Select) return;
            e.accepted = true;
            if (!e.isAutoRepeat) page.turnBack();
        }
    }
    // Leaving the banner, Play's glass still has Home's background in it. On the page it has none,
    // and `shown` makes up for what a button lets through of it.
    Under { id: shade; sourceItem: page.stage; shown: page.fromBanner ? 1 + (1 / 0.7 - 1) * page.g : 1; live: page.visible && !App.player.active && !Nav.scrolling }
    Shield {
        // A click on what is on its way back, or on the button it came from, is one more change of mind.
        onClicked: m => {
            if (!page.leaving) return;
            const r = page.stage.fromTile ? page.stage.at : page.fromBanner ? page.start.details : null;
            if (r && m.x >= r.x && m.x <= r.x + r.width && m.y >= r.y && m.y <= r.y + r.height) page.turnBack();
        }
    }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()
    TapHandler { acceptedButtons: Qt.BackButton; onTapped: page.leave() }

    // With the mouse there is no focus to follow, so the sections fill in as they scroll up.
    Connections {
        target: scroller
        enabled: page.visible
        function onAtChanged() {
            page.motion.scroll = scroller.at;
            if (!App.mouse || page.leaving) return;
            page.motion.focusSection(scroller.at < 24 ? -1 : scroller.at < scroller.most * 0.6 ? 0 : page.infoSection);
        }
    }

    // The tile's own words, on the same way as the page's, for as long as they are still the tile's.
    Item {
        id: borrowed
        readonly property var from: page.lent
        readonly property real grown: from ? page.stage.at.width / from.width * (1 + 0.1 * page.motion.tileCatch) : 1
        function placeX(x) { return page.stage.at.x + page.stage.at.width / 2 + (x - from.width / 2) * grown; }
        function placeY(y) { return page.stage.at.y + page.stage.at.height / 2 + (y - page.stage.at.height / page.stage.at.width * from.width / 2) * grown; }
        anchors.fill: parent
        visible: from !== null && page.motion.artVisible && page.motion.handover < 1
        component Own: Words {
            property var told
            property var way: null
            property real head // how wide its first line is
            onLineLaidOut: line => { if (line.number === 0) head = line.implicitWidth; }
            property real into: way ? way.grown : borrowed.grown
            visible: !!told && opacity > 0.002
            text: told ? told.text : ""
            width: told ? told.width : 0
            wrapMode: Text.WordWrap
            transform: Scale { origin.y: baselineOffset; xScale: into; yScale: into }
            x: way ? way.x : told ? borrowed.placeX(told.x) : 0
            y: (way ? way.y : told ? borrowed.placeY(told.y + told.base) : 0) - baselineOffset
        }
        Own {
            id: written
            told: borrowed.from && !borrowed.from.logo ? borrowed.from.name : null
            way: page.nameWay
            opacity: page.own ? 0 : 1
            size: 34
            weight: Font.DemiBold
            maximumLineCount: 2
            lineHeight: told && told.lines > 1 ? 0.98 : 1
        }
        Own {
            told: borrowed.from ? borrowed.from.line : null
            way: page.lineWay
            opacity: way ? (page.own ? 0 : 1) : told ? borrowed.from.lit * page.motion.tileWords : 0
            size: Theme.detail
            weight: Font.Medium
            color: told ? page.lineColor : Theme.secondary
        }
        Own {
            told: borrowed.from ? borrowed.from.about : null
            way: page.aboutWay
            opacity: told ? borrowed.from.lit * page.motion.tileWords : 0
            size: Theme.detail
            lineHeight: 1.16
            maximumLineCount: 3
        }
    }

    Melt {
        readonly property var drawnAs: page.lent ? page.lent.logo : null
        on: drawnAs !== null && page.motion.artVisible
        opacity: page.stage.spoken
        turn: page.motion.melted
        logo: drawnAs ? drawnAs.source : ""
        asked: drawnAs ? drawnAs.asked : 0 // as the tile asks for it, so that it is there at once
        name: title
        lines: title.lineCount
        ink: Qt.rect(0, title.baselineOffset - page.high, title.contentWidth, page.high + page.deep)
        to: on ? Qt.rect(page.nameWay.x, page.nameWay.y - page.high * page.nameWay.size, title.contentWidth * page.nameWay.size, (page.high + page.deep) * page.nameWay.size) : Qt.rect(0, 0, 1, 1)
        // The logo keeps the name's left edge and foot, and grows with it.
        from: on ? Qt.rect(to.x, to.y + to.height - drawnAs.height * page.nameWay.grown, drawnAs.width * page.nameWay.grown, drawnAs.height * page.nameWay.grown) : Qt.rect(0, 0, 1, 1)
    }

    Item {
        id: carrier
        width: Theme.w
        height: Theme.h
        opacity: page.stage.spoken * (page.fromBanner || page.lent ? 1 : page.motion.sinkWords * page.motion.cover)
        visible: opacity > 0.001
        // The first screen lives inside the picture's frame, at its scale.
        transform: [
            Scale { xScale: page.stage.k; yScale: page.stage.k },
            Translate { x: page.stage.at.x; y: page.stage.at.y + page.stage.at.height - page.stage.k * Theme.h },
            Scale { xScale: page.ks; yScale: page.ks },
            Translate { x: page.tx; y: page.ty },
            Scale {
                origin.x: Theme.w / 2; origin.y: Theme.h / 2
                xScale: App.reduced ? 1 : 1 - 0.035 * (1 - page.stage.spoken)
                yScale: xScale
            }
        ]

        Page {
            id: scroller
            anchors.fill: parent
            current: page.visible && !page.leaving
            headroom: 60
            bottomSpace: 100
            onPaged: offset => {
                const section = offset < 24 ? -1 : offset < most * 0.6 ? 0 : page.infoSection;
                page.motion.focusSection(section);
                if (section < 0) play.forceActiveFocus();
                else if (section === page.infoSection) info.forceActiveFocus();
                else shots.go(shots.current);
            }
            // Held inside the picture until it fills the window.
            clip: page.stage.g < 1 && page.stage.fromTile

            Item {
                width: Theme.w
                height: Theme.h - 178 // the next section peeks in under the buttons
                Column {
                    id: first
                    x: Theme.safeX
                    width: page.wide
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 30

                    Ride {
                        link: page.motion.links[GameMotion.Publisher]
                        visible: page.game.publisher !== ""
                        fade: page.late(0.3, 0.5)
                        height: publisher.height + 14
                        // It keeps clear of the name, which is larger than its frame until the page is there.
                        lift: page.nameWay ? page.nameWay.inY - 0.74 * title.fontInfo.pixelSize * (page.nameWay.inSize - 1) : 0
                        Words {
                            id: publisher
                            text: page.game.publisher
                            size: Theme.caption
                            weight: Font.DemiBold
                            color: Theme.secondary
                        }
                    }
                    Ride {
                        id: name
                        link: page.motion.links[GameMotion.Title]
                        width: parent.width
                        height: title.height
                        Words {
                            id: title
                            property real head
                            onLineLaidOut: line => { if (line.number === 0) head = line.implicitWidth; }
                            width: Math.min(1300, parent.width)
                            text: page.game.title
                            size: 100
                            weight: Font.Bold
                            font.letterSpacing: -2.5
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                            fontSizeMode: Text.Fit
                            minimumPixelSize: 60
                            height: Math.min(implicitHeight, 185 / 0.76) // as Home cuts it
                            verticalAlignment: Text.AlignBottom
                            lineHeight: 0.98
                            Accessible.role: Accessible.Heading
                            opacity: !page.lent || page.lent.logo || page.own ? 1 : 0
                            transform: Carried { way: page.nameWay; base: title.baselineOffset }
                        }
                    }
                    Item { width: 1; height: 22 }
                    Ride {
                        id: tags
                        link: page.motion.links[GameMotion.Genres]
                        height: 38
                        Row {
                            height: 38
                            transform: [
                                Scale { origin.y: genres.y; xScale: page.lineScale; yScale: xScale },
                                Translate { y: page.lineShift },
                                Carried { way: page.lineWay; base: genres.y + genres.baselineOffset }
                            ]
                            Words {
                                id: genres
                                visible: text !== ""
                                text: page.game.genres.slice(0, 2).join(", ")
                                size: Theme.callout - 2
                                weight: Font.Medium
                                color: page.lineColor
                                rightPadding: third.visible ? 0 : 20
                                opacity: page.sameLine ? (page.own ? 1 : 0) : page.lent ? page.rest : 1
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            // Home has room for two.
                            Words {
                                id: third
                                visible: page.game.genres.length > 2
                                opacity: page.late(0.3, 0.5)
                                text: ", " + (page.game.genres[2] ?? "")
                                size: genres.size
                                weight: Font.Medium
                                color: Theme.secondary
                                rightPadding: 20
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Repeater {
                                model: [page.mode.lines, page.mode.fps + " FPS"]
                                Item {
                                    required property string modelData
                                    required property int index
                                    opacity: page.late(0.3, 0.5)
                                    width: badge.width + 12
                                    height: 38
                                    Rectangle {
                                        id: badge
                                        width: note.implicitWidth + 20
                                        height: 31
                                        radius: 7
                                        color: "#33ffffff"
                                        anchors.verticalCenter: parent.verticalCenter
                                        Words { id: note; anchors.centerIn: parent; text: modelData; size: 19; weight: Font.Bold; font.letterSpacing: 0.6; font.features: { "tnum": 1 } }
                                    }
                                }
                            }
                        }
                    }
                    Item { width: 1; height: 18; visible: page.game.summary !== "" }
                    // Two lines, each on its own link.
                    Item {
                        id: summary
                        width: 880
                        height: lines[1] ? 82 : 41
                        visible: page.game.summary !== ""
                        FontMetrics { id: ruler; font.family: "Kumori Text"; font.pixelSize: Theme.body }
                        // Where the first line ends: the last word that still fits.
                        readonly property var lines: {
                            if (ruler.font.pixelSize !== Theme.body) return ["", ""]; // not set up yet
                            const text = page.game.summary, words = text.split(" ");
                            let end = 0;
                            for (let i = 0; i < words.length; ++i) {
                                const next = end + words[i].length + (i ? 1 : 0);
                                if (ruler.advanceWidth(text.slice(0, next)) > width) return [text.slice(0, end), text.slice(end).trim()];
                                end = next;
                            }
                            return [text, ""];
                        }
                        // From the banner there is no room between the genres and Play at first. Play goes ahead,
                        // and the lines come up in the gap it leaves.
                        transform: Translate { y: 0.32 * buttons.lift }
                        Ride {
                            link: page.motion.links[GameMotion.Line1]
                            fade: page.late(0.4, 0.4)
                            width: parent.width; height: 41
                            Words { width: parent.width; text: summary.lines[0]; color: Theme.secondary }
                        }
                        Ride {
                            y: 41
                            link: page.motion.links[GameMotion.Line2]
                            fade: page.late(0.4, 0.4)
                            width: parent.width; height: 41
                            Words { width: parent.width; text: summary.lines[1]; color: Theme.secondary }
                        }
                    }
                    Item { width: 1; height: 38 }
                    Row {
                        id: bottom
                        spacing: 42
                        Ride {
                            link: page.motion.links[GameMotion.Buttons]
                            lift: page.clear
                            fade: page.rest
                            soft: false
                            least: 0.02
                            width: buttons.width
                            height: buttons.height
                            // The round buttons come out from behind Play's edge, one after the other. Each has its
                            // place from the edge of the one before it, so no two ever touch.
                            Item {
                                id: buttons
                                readonly property real drawn: App.reduced ? 1 : page.motion.morph
                                readonly property real raw: App.reduced ? 1 : page.motion.bud
                                readonly property real last: App.reduced ? 1 : page.motion.trail
                                readonly property real pull: App.reduced ? 0 : page.motion.budPull
                                readonly property real tail: App.reduced ? 0 : page.motion.trailPull
                                // From the banner's Play to the page's, at its true size all the way.
                                readonly property var from: page.fromBanner ? page.start.play : null
                                function mix(a, b) { return a + (b - a) * page.g; }
                                // Play is down in its place a little before the page is.
                                readonly property real ahead: 1 - Math.pow(Math.max(0, 1 - page.g), 1.5)
                                function go(a, b) { return a + (b - a) * ahead; }
                                readonly property real slide: from ? (go(from.x, first.x) - page.tx) / page.ks - first.x : 0
                                readonly property real lift: from ? (go(from.y, first.y + bottom.y) - page.ty) / page.ks - first.y - bottom.y : 0
                                transform: [
                                    Scale { xScale: 1 / page.ks; yScale: xScale },
                                    Translate { x: buttons.slide; y: buttons.lift }
                                ]
                                readonly property real gap: 20
                                height: from ? mix(from.height, 86) : 86
                                width: play.full + (end.visible ? end.width + gap : 0) + (store.visible ? store.width + gap : 0) + heart.width + tune.width + 2 * gap
                                function held(v) { return Math.max(0, Math.min(1, v)); }
                                function size(v) { return 0.5 + 0.5 * Math.max(0, v); }
                                function seen(v) { const t = held(v / 0.4); return t * t * (3 - 2 * t); }
                                function space(v) { return gap * (0.4 + 0.6 * Math.max(0, v)); }
                                // A wide one draws out by no more than a round one, or its words would.
                                function tug(item, pull) { return pull * Math.min(1, 86 / item.width); }
                                // Where one ends as it is drawn, and where another has to lie to begin at `left`.
                                function edge(item, v, pull) { return item.x + item.width * (1 + size(v) * (1 + tug(item, pull))) / 2; }
                                function place(item, left, v, pull) { return left - item.width * (1 - size(v) * (1 + tug(item, pull))) / 2; }
                                Action {
                                    id: play
                                    main: true
                                    readonly property real full: Math.max(190, implicitWidth)
                                    z: lit ? 5 : 3
                                    landing: true
                                    icon: "play"
                                    under: page.fromBanner && Nav.ground ? Nav.ground : shade
                                    over: under === shade ? null : shade
                                    nudge: buttons.from ? Qt.point((buttons.from.x - first.x) * (1 - buttons.ahead), (buttons.from.y - first.y - bottom.y) * (1 - buttons.ahead)) : Qt.point(0, 0)
                                    text: page.running ? "Resume" : "Play"
                                    inset: 40
                                    height: buttons.height
                                    width: buttons.from ? buttons.mix(buttons.from.width, full) : full * (0.74 + 0.26 * Math.max(0, buttons.drawn))
                                    onActiveFocusChanged: if (activeFocus) page.toButtons()
                                    onClicked: if (!page.turnBack()) App.player.play(page.game)
                                }
                                Action {
                                    id: end
                                    visible: page.running
                                    opacity: buttons.seen(buttons.raw)
                                    x: buttons.place(end, play.width + buttons.space(buttons.raw), buttons.raw, buttons.pull)
                                    transform: Drawn { item: end; pull: buttons.tug(end, buttons.pull) }
                                    y: (buttons.height - height) / 2
                                    scale: buttons.size(buttons.raw) + rise
                                    under: shade
                                    text: "End Game"
                                    danger: true
                                    inset: 36
                                    height: 86
                                    onActiveFocusChanged: if (activeFocus) page.toButtons()
                                    onClicked: if (!page.turnBack()) Nav.ask(page.game.title, () => App.player.quitRunning(page.game))
                                }
                                Action {
                                    id: store
                                    visible: page.game.stores > 1 && !page.running
                                    opacity: buttons.seen(buttons.raw)
                                    x: buttons.place(store, play.width + buttons.space(buttons.raw), buttons.raw, buttons.pull)
                                    transform: Drawn { item: store; pull: buttons.tug(store, buttons.pull) }
                                    y: (buttons.height - height) / 2
                                    scale: buttons.size(buttons.raw) + rise
                                    icon: "bag"
                                    under: shade
                                    text: { App.settings.storeRevision; return App.settings.storeName(page.game); }
                                    label: "Launch from " + text
                                    inset: 36
                                    height: 86
                                    onActiveFocusChanged: if (activeFocus) page.toButtons()
                                    turns: true
                                    still: !page.choosing
                                    onClicked: if (!page.turnBack()) { page.choosing = true; App.settings.cycleStore(page.game); page.choosing = false; }
                                }
                                Action {
                                    id: heart
                                    readonly property Item before: end.visible ? end : store.visible ? store : null
                                    readonly property bool on: { App.model.favoriteRevision; return App.model.isFavorite(page.game); }
                                    opacity: buttons.seen(buttons.raw)
                                    x: buttons.place(heart, (before ? buttons.edge(before, buttons.raw, buttons.pull) : play.width) + buttons.space(buttons.raw), buttons.raw, buttons.pull)
                                    transform: Drawn { item: heart; pull: buttons.pull }
                                    y: (buttons.height - height) / 2
                                    scale: buttons.size(buttons.raw) + rise
                                    // Only for a pointer that goes to it, not one it slides under.
                                    followsPointer: App.moving
                                    icon: on ? "heart-fill" : "heart"
                                    under: shade
                                    label: on ? "Remove from Favorites" : "Add to Favorites"
                                    inset: 26
                                    width: 86
                                    height: 86
                                    onActiveFocusChanged: if (activeFocus) page.toButtons()
                                    onClicked: if (!page.turnBack()) App.model.setFavorite(page.game, !on)
                                }
                                Action {
                                    id: tune
                                    opacity: buttons.seen(buttons.last)
                                    x: buttons.place(tune, buttons.edge(heart, buttons.raw, buttons.pull) + buttons.space(buttons.last), buttons.last, buttons.tail)
                                    transform: Drawn { item: tune; pull: buttons.tail }
                                    y: (buttons.height - height) / 2
                                    scale: buttons.size(buttons.last) + rise
                                    followsPointer: App.moving
                                    icon: "sliders-horizontal"
                                    under: shade
                                    label: "Stream Settings"
                                    inset: 26
                                    width: 86
                                    height: 86
                                    onActiveFocusChanged: if (activeFocus) page.toButtons()
                                    onClicked: if (!page.turnBack()) sheet.active = true
                                }
                            }
                        }
                        Ride {
                            link: page.motion.links[GameMotion.Caption]
                            lift: page.clear
                            fade: page.late(0.45, 0.45)
                            soft: false
                            anchors.verticalCenter: parent.verticalCenter
                            height: history.height
                            Column {
                                id: history
                                spacing: 4
                                transform: Translate { x: buttons.slide + buttons.width * (1 / page.ks - 1); y: buttons.lift }
                                Words {
                                    text: { App.settings.storeRevision; return page.running ? "Still running" : App.settings.standing(page.game) || App.model.playedLine(page.game); }
                                    size: Theme.caption
                                    weight: Font.DemiBold
                                    color: "#e0ffffff"
                                }
                                Changing {
                                    text: { App.model.historyChecked; App.settings.storeRevision; return App.model.hoursLine(page.game); }
                                    leads: true
                                    still: !page.choosing
                                    pace: 0.46
                                    visible: text !== ""
                                    size: Theme.detail
                                    weight: Font.Medium
                                    color: "#9affffff"
                                }
                            }
                        }
                    }
                }
            }

            // ---- Below the first screen ----
            Item {
                width: Theme.w
                height: lower.height + 34
                readonly property var link: page.motion.links[GameMotion.Lower]
                opacity: Math.max(0, Math.min(1, (link.q - 0.3) / 0.5)) * page.late(0.45, 0.45)
                transform: Translate { y: page.motion.links[GameMotion.Lower].dy }
                Column {
                    id: lower
                    x: Theme.safeX
                    y: 34
                    width: page.wide
                    spacing: 44

                    Column {
                        visible: page.hasShots
                        width: parent.width
                        spacing: 34
                        Reveal { motion: page.motion; section: 0; height: 36; width: 400; Words { text: "Screenshots"; size: Theme.body; weight: Font.Bold; color: Theme.secondary } }
                        Item {
                            id: shots
                            width: parent.width
                            height: page.column * 9 / 16
                            property int current: 0
                            activeFocusOnTab: true
                            readonly property int count: page.game.screenshots.length
                            // The row slides by whole places; `lead` is the picture at its left edge.
                            property int lead: 0
                            readonly property int last: Math.max(0, count - page.shotColumns)
                            readonly property real reach: last * page.pitch
                            function landFrom(x, key) {
                                const at = Math.round(along.to / page.pitch), end = Math.min(count, at + page.shotColumns);
                                let best = at, least = 1e9;
                                for (let i = at; i < end; ++i) {
                                    const d = Math.abs(Theme.safeX + (i - at) * page.pitch - x / Theme.unit);
                                    if (d < least) { least = d; best = i; }
                                }
                                go(best);
                                return true;
                            }
                            function go(i) {
                                current = i;
                                show(i);
                                strip.itemAt(i).shot.forceActiveFocus(Qt.OtherFocusReason);
                            }
                            function slideTo(i) {
                                lead = Math.max(0, Math.min(last, i));
                                along.to = lead * page.pitch;
                            }
                            function show(i) { slideTo(Math.max(i - page.shotColumns + 1, Math.min(Math.round(along.to / page.pitch), i))); }
                            function turn(by) { slideTo(Math.round(along.to / page.pitch) + by * (page.shotColumns - 1)); }
                            // The places have changed size with the window.
                            function fit() {
                                lead = Math.min(lead, last);
                                const slot = strip.itemAt(current);
                                if (slot && slot.shot.activeFocus) show(current);
                                along.snap(lead * page.pitch);
                            }
                            onReachChanged: Qt.callLater(fit)
                            Keys.onPressed: e => {
                                if (e.key !== Qt.Key_Left && e.key !== Qt.Key_Right || App.mouse) return;
                                e.accepted = true;
                                const to = current + (e.key === Qt.Key_Left ? -1 : 1);
                                if (to >= 0 && to < count) go(to);
                            }
                            // The same spring as a shelf's.
                            Spring { id: along; response: App.reduced ? 0.09 : 0.4; near: 0.05 }
                            // Let go between two places, it goes on to the nearer one.
                            Timer { id: gather; interval: 160; onTriggered: { along.wheel(0, page.pitch, shots.reach, page.pitch); shots.lead = Math.round(along.to / page.pitch); } }
                            function push(e) {
                                const d = e.angleDelta.x || e.angleDelta.y;
                                if (e.pixelDelta.x !== 0) along.snap(Math.max(0, Math.min(reach, along.value - e.pixelDelta.x / Theme.unit)));
                                else if (d) along.wheel(-d / 120, page.pitch, reach);
                                else return;
                                gather.restart();
                            }
                            // From one side of the window to the other, for the arrows in its margins.
                            Item {
                                id: band
                                x: -Theme.safeX
                                width: Theme.w
                                height: parent.height
                                HoverHandler { id: over }
                                WheelHandler {
                                    orientation: Qt.Horizontal
                                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                    onWheel: e => shots.push(e)
                                }
                                WheelHandler {
                                    acceptedModifiers: Qt.ShiftModifier
                                    acceptedDevices: PointerDevice.Mouse
                                    onWheel: e => shots.push(e)
                                }
                                Repeater {
                                    id: strip
                                    model: page.game.screenshots
                                    Item {
                                        id: slot
                                        required property int index
                                        required property string modelData
                                        readonly property alias shot: shot
                                        readonly property real from: index * page.pitch - along.value
                                        // How far out over either safe edge it is. One that is out is gone.
                                        readonly property real out: Math.max(from + width - page.wide, -from) / width
                                        x: Theme.safeX + from
                                        width: page.column
                                        height: page.column * 9 / 16
                                        z: shot.lit ? 1 : 0
                                        opacity: Math.max(0, Math.min(1, 1 - 1.5 * (out - 0.02)))
                                        Reveal {
                                            anchors.fill: parent
                                            motion: page.motion
                                            section: 0
                                            item: slot.index
                                            Press {
                                                id: shot
                                                anchors.fill: parent
                                                label: "Screenshot " + (slot.index + 1) + " of " + shots.count
                                                activeFocusOnTab: false
                                                followsPointer: slot.out < 0.5
                                                onActiveFocusChanged: if (activeFocus) { shots.current = slot.index; page.near(0); if (!App.mouse) scroller.reveal(shots, 80, 60); }
                                                onClicked: if (slot.out < 0.5 || !App.mouse) { viewer.start = slot.index; viewer.active = true; }
                                                scale: 1 + (App.reduced ? 0 : 0.05 * rise.value - 0.03 * dip.value)
                                                Spring { id: rise; to: shot.lit ? 1 : 0; response: 0.44; damping: 0.84 }
                                                Spring { id: dip; to: shot.pressed ? 1 : 0; response: 0.2; damping: 1 }
                                                RectangularShadow { anchors.fill: parent; radius: Theme.artRadius; blur: 60; offset.y: 18; color: Qt.rgba(0, 0, 0, 0.55 * rise.value); visible: rise.value > 0.01 }
                                                Art { anchors.fill: parent; radius: Theme.artRadius; source: slot.modelData; empty: "#14ffffff"; drawn: page.column }
                                            }
                                        }
                                    }
                                }
                                Turner { icon: "caret-left"; label: "Back"; x: 4; pointed: over.hovered; wanted: along.value > 1; onClicked: shots.turn(-1) }
                                Turner { icon: "caret-right"; label: "More"; x: band.width - width - 4; pointed: over.hovered; wanted: along.value < shots.reach - 1; onClicked: shots.turn(1) }
                            }
                        }
                    }

                    // Focus reaches this far down so the page scrolls to it.
                    FocusScope {
                        id: info
                        width: parent.width
                        height: columns.height
                        activeFocusOnTab: !shop.visible // which has the focus then
                        onActiveFocusChanged: if (activeFocus) { page.near(page.infoSection); if (!App.mouse) scroller.scrollTo(scroller.most); }
                        Item {
                            id: columns
                            // The text takes two of the columns where there are more than three.
                            readonly property int wordy: page.game.summary === "" ? 0 : Math.min(2, page.shotColumns - 2)
                            height: Math.max(wordy ? about.height : 0, facts.height, served.height)
                            Reveal {
                                visible: page.game.summary !== ""
                                motion: page.motion; section: page.infoSection; item: 0
                                width: Math.min(880, columns.wordy * page.pitch - page.shotGap); height: about.height
                                Column {
                                    id: about
                                    width: parent.width
                                    spacing: 16
                                    Words { text: "About"; weight: Font.Bold; color: Theme.secondary }
                                    Words { width: parent.width; text: page.game.summary; size: 28; color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.2; elide: Text.ElideNone }
                                }
                            }
                            Reveal {
                                motion: page.motion; section: page.infoSection; item: 1
                                x: columns.wordy * page.pitch; width: page.column; height: facts.height
                                Facts {
                                    id: facts
                                    width: parent.width
                                    title: "Information"
                                    rows: [["Publisher", page.game.publisher], ["Genres", page.game.genres.join(", ")]]
                                }
                            }
                            Reveal {
                                motion: page.motion; section: page.infoSection; item: 2
                                x: (columns.wordy + 1) * page.pitch; width: page.column; height: served.height
                                Column {
                                    id: served
                                    width: parent.width
                                    spacing: Theme.group
                                    Facts {
                                        width: parent.width
                                        title: "On GeForce NOW"
                                        rows: [
                                            ["Launches from", (App.settings.storeRevision, App.settings.storeLine(page.game))],
                                            ["Your stream", page.mode.lines + ", " + page.mode.fps + " fps" + (App.settings.codec === "auto" || page.running ? "" : ", " + ({ av1: "AV1", hevc: "HEVC", h264: "H.264" })[App.settings.codec])],
                                            ["Last played", App.model.playedLine(page.game).replace(/^Played (.)/, (m, c) => c.toUpperCase())]
                                        ]
                                    }
                                    Action {
                                        id: shop
                                        readonly property url at: { App.settings.storeRevision; return App.settings.storePage(page.game); }
                                        visible: at.toString() !== ""
                                        text: "View Store Page"
                                        icon: "arrow-square-out"
                                        textSize: Theme.caption
                                        inset: 28
                                        height: 64
                                        onClicked: App.openLink(at)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // In the corners of the window, not of what is growing in it.
        Item {
        id: corners
        width: Theme.w
        height: Theme.h
        transform: [
            Translate { x: -page.tx; y: -page.ty },
            Scale { xScale: 1 / page.ks; yScale: xScale }
        ]
        // What is left of this month's time.
        Ride {
            // Only on a page that fills the window, and out of the way of what scrolls up under it.
            readonly property real near: Math.max(0, Math.min(1, (page.g - 0.6) / 0.35))
            fade: (page.fromBanner ? page.late(0.45, 0.45) : App.reduced ? 1 : near * near * (3 - 2 * near)) * Math.max(0, 1 - scroller.at / 140)
            link: page.motion.links[GameMotion.Hours]
            visible: App.model.timeLeft !== "" && !App.model.unlimited
            x: Theme.w - Theme.safeX - hours.width
            y: 60
            width: hours.width
            height: hours.height
            Row {
                id: hours
                spacing: 12
                Icon { name: "clock"; size: 26; color: Theme.secondary; anchors.verticalCenter: parent.verticalCenter }
                Words { text: App.model.timeLeft + " left this month"; size: Theme.detail; weight: Font.DemiBold; color: Theme.secondary; font.features: { "tnum": 1 } }
            }
        }
        // A way back for the mouse, where a window's own would be.
        Press {
            id: backButton
            x: 32
            y: 32
            width: 72
            height: 72
            label: "Back"
            activeFocusOnTab: false
            followsPointer: false
            visible: opacity > 0
            opacity: App.mouse && !page.leaving && page.motion.grow > 0.98 ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
            onClicked: page.leave()
            Rectangle { anchors.fill: parent; radius: height / 2; color: backButton.hovered ? "#fafafa" : scroller.at > 40 ? "#f21a1a1a" : "#66161616"; Behavior on color { ColorAnimation { duration: 110 } } }
            Icon { anchors.centerIn: parent; name: "arrow-left"; size: 32; color: backButton.hovered ? Theme.ink : Theme.primary }
        }
        }
    }

    function toButtons() { motion.focusSection(-1); if (!App.mouse && scroller.to > 0.5) scroller.scrollTo(0, 0.55); }
    function near(k) { if (!App.mouse) motion.focusSection(k); }

    Loader {
        id: sheet
        parent: Nav.scopeRoot // beside the page, which its glass looks through
        z: 100
        active: false
        anchors.fill: parent
        sourceComponent: StreamSheet { onClosed: sheet.active = false }
    }
    Loader {
        id: viewer
        property int start: 0
        active: false
        anchors.fill: parent
        sourceComponent: Screenshots {
            urls: page.game.screenshots
            index: viewer.start
            onClosed: { const i = index; viewer.active = false; if (!App.mouse) shots.go(i); }
        }
    }

    // As a shelf's.
    component Turner: Press {
        id: turner
        property string icon
        property bool wanted: false
        property bool pointed: false // at the row
        width: 56
        height: 96
        activeFocusOnTab: false
        followsPointer: false
        anchors.verticalCenter: parent.verticalCenter
        z: 5
        enabled: wanted
        opacity: wanted && pointed && App.mouse ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
        Rectangle { anchors.fill: parent; radius: width / 2; color: turner.hovered ? "#33ffffff" : "#14ffffff"; Behavior on color { ColorAnimation { duration: 110 } } }
        Icon { anchors.centerIn: parent; name: turner.icon; size: 32; color: Theme.primary }
    }

    component Facts: Column {
        id: facts
        property string title
        property var rows
        spacing: 16
        Words { text: facts.title; weight: Font.Bold; color: Theme.secondary }
        Repeater {
            model: facts.rows.filter(r => r[1])
            Column {
                required property var modelData
                width: facts.width
                spacing: 4
                Words { text: modelData[0]; size: Theme.detail; weight: Font.DemiBold; color: Theme.tertiary }
                Words { width: parent.width; text: modelData[1]; size: 28; weight: Font.DemiBold; wrapMode: Text.WordWrap }
            }
        }
    }
}
