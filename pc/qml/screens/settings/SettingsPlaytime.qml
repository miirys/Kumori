import QtQuick
import Kumori

// What has been played with Kumori here, or on every device once the account's own list is in: the
// month at a glance, then day by day, or the games by hours.
PanePage {
    id: page
    changing: stage.turning && tall.moving
    title: "Playtime"
    property bool byGame: false
    property int at1: 0
    property int at2: 0
    property string open
    readonly property int per: 6
    readonly property var none: ({ id: "", title: "", time: "", when: "", art: "", parts: [], count: 0, share: 0 })
    readonly property string list: App.model.accountHistory
    Component.onCompleted: App.model.readAccountHistory()
    // NVIDIA's list can take its time, or never come. After a while what there is has to do.
    property bool waited: false
    readonly property bool waits: list === "reading" || !App.model.historyChecked
    onWaitsChanged: waited = false
    Timer { interval: 10000; running: page.waits && !page.waited; onTriggered: page.waited = true }
    readonly property var days: App.model.playedDays
    // Whole days, until there are enough rows for a page.
    readonly property var dayPages: {
        const out = [];
        let rows = per;
        for (const d of days) {
            if (rows >= per) { out.push([]); rows = 0; }
            out[out.length - 1].push(d);
            rows += d.games.length;
        }
        return out;
    }
    readonly property var all: App.model.playedGames
    readonly property int pages: Math.max(1, byGame ? Math.ceil(all.length / per) : dayPages.length)
    readonly property int now: Math.min(byGame ? at2 : at1, pages - 1)
    readonly property var sum: { App.model.playedGames; App.model.timeLeft; return App.model.playSummary(); }
    readonly property var favourites: App.model.playedGames.slice(0, 3)
    function turn(by) {
        const n = now + by;
        if (n < 0 || n >= pages) return;
        open = "";
        if (byGame) at2 = n; else at1 = n;
    }
    function count(n) { return n === 1 ? "1 session" : n.toLocaleString(Qt.locale(), "f", 0) + " sessions"; }

    Rectangle {
        width: parent.width
        height: glance.height + 56
        radius: Theme.panelRadius
        color: "#13ffffff"
        Column {
            id: glance
            x: 28
            y: 28
            width: parent.width - 56
            spacing: 26
            Row {
                spacing: 56
                Figure { visible: value !== ""; value: page.sum.month ?? ""; label: "this month" }
                Figure { value: page.sum.used; label: "last 30 days" }
                Figure { visible: App.model.unlimited || App.model.timeLeft !== ""; value: App.model.unlimited ? "Unlimited" : App.model.timeLeft; label: App.model.unlimited ? "time left" : "left this month" }
            }
            Row {
                visible: page.favourites.length > 0
                spacing: 28
                Repeater {
                    model: page.favourites
                    Row {
                        id: top
                        required property var modelData
                        spacing: 14
                        Thumb { source: top.modelData.art; width: 96; height: 54; radius: 10 }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Words { width: Math.min(230, implicitWidth); text: top.modelData.title; size: Theme.detail; weight: Font.DemiBold }
                            Words { text: top.modelData.time; size: Theme.detail; color: Theme.tertiary }
                        }
                    }
                }
            }
        }
    }
    Loader {
        id: signing
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: false
        z: 100
        source: active ? "qrc:/qt/qml/Kumori/AccountSheet.qml" : ""
        Connections { target: signing.item; function onClosed() { signing.active = false; } }
    }
    Segments {
        visible: page.all.length > 0
        each: 200
        landing: true
        options: [{ value: false, text: "By Day" }, { value: true, text: "By Game" }]
        value: page.byGame
        onPicked: v => { page.byGame = v; page.open = ""; }
    }
    Group {
        visible: page.all.length === 0
        Words { x: 28; height: 80; verticalAlignment: Text.AlignVCenter; text: page.waits && !page.waited ? "Loading your play history\u2026" : App.model.historyChecked ? "No playtime yet" : "No playtime on this PC yet"; color: Theme.secondary }
    }
    // The days or the games, a page of them at a time. The rows of the last page go off to one side, and
    // those of the next come in from the other, one after the other. The surfaces they lie on stay and
    // stretch to fit, and what is below makes room.
    Item {
        id: stage
        visible: page.all.length > 0
        width: parent.width
        height: tall.value
        property Item now: null
        property Item next: null  // still being made
        property bool turning: false
        property bool paged: false // with the list that is there now, and not a moment before it
        readonly property real slow: 1.6 // against a page of Settings: there is less to see, so it can take its time
        readonly property Item lays: now?.rows ?? null
        readonly property real goal: lays ? lays.height + (paged ? 40 + 64 : 0) : 0
        readonly property string view: page.byGame + " " + page.now + " " + page.pages
        onViewChanged: Qt.callLater(show)
        Component.onCompleted: show()
        onGoalChanged: if (turning) tall.to = goal; else tall.snap(goal)
        Spring { id: tall; response: App.reduced ? 0.09 : 0.42 * stage.slow; damping: 1; near: 0.3; onMovingChanged: if (!moving) stage.turning = false }
        Timer { id: soon; interval: 400; onTriggered: stage.prepare() }

        // The one that can be had for something else: gone, or else the furthest on its way out.
        function free() { return [one, two, three].filter(l => l !== now && l !== next).sort((a, b) => a.here - b.here)[0]; }
        function find(byGame, n) { return [one, two, three].find(l => l.byGame === byGame && l.n === n); }
        function show() {
            if (now && now.byGame === page.byGame && now.n === page.now) { next = null; paged = page.pages > 1; return; }
            next = find(page.byGame, page.now) ?? null;
            if (!next) { const leaf = free(); next = leaf; leaf.put(page.byGame, page.now); }
            if (next && next.ready) swap();
        }
        function swap() {
            const old = now, leaf = next;
            next = null;
            turning = !!old;
            paged = page.pages > 1;
            now = leaf;
            const by = !old ? 0 : old.byGame !== leaf.byGame ? leaf.byGame ? 1 : -1 : leaf.n > old.n ? 1 : -1;
            leaf.come(120 * by, old);
            if (old) old.go(-72 * by);
            soon.restart();
        }
        // The other tab is made ahead, so that it is there at once.
        function prepare() {
            const n = page.byGame ? page.at1 : page.at2;
            if (!next && !find(!page.byGame, n)) free().put(!page.byGame, n);
        }
        Folds { id: sheets; slow: stage.slow }
        Leaf { id: one }
        Leaf { id: two }
        Leaf { id: three }
        // It hangs from the end of the list, and goes when one page is all there is.
        Row {
            property string at
            Binding on at { when: page.pages > 1; value: (page.now + 1) + " of " + page.pages; restoreMode: Binding.RestoreNone }
            y: tall.value - height
            z: 1
            visible: turns.value > 0
            opacity: turns.value
            enabled: stage.paged
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 22
            Spring { id: turns; to: stage.paged ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.5 : 0.24; damping: 1; near: 0.004 }
            Action { icon: "caret-left"; label: "Previous page"; height: 64; landing: page.now >= page.pages - 1; opacity: page.now === 0 ? 0.4 : 1; onClicked: page.turn(-1) }
            Words { width: 140; height: 64; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; text: parent.at; weight: Font.DemiBold; color: Theme.secondary }
            Action { icon: "caret-right"; label: "Next page"; height: 64; landing: page.now < page.pages - 1; opacity: page.now >= page.pages - 1 ? 0.4 : 1; onClicked: page.turn(1) }
        }
    }
    // The account's own list, once it is needed to say something about it.
    Group {
        visible: account.about !== undefined
        Entry {
            id: account
            readonly property var about: ({
                "sign-in": ["NVIDIA Playtime", "Adds what you played on other devices", "Sign In"],
                "expired": ["Your NVIDIA sign-in has expired", "", "Sign In"],
                "error": ["NVIDIA Playtime", "Can\u2019t reach NVIDIA", "Try Again"],
                "reading": page.waited ? ["NVIDIA Playtime", "NVIDIA hasn\u2019t answered yet", "Try Again"] : undefined
            })[page.list]
            title: about?.[0] ?? ""
            detail: about?.[1] ?? ""
            value: about?.[2] ?? ""
            chevron: true
            onClicked: signing.active = true
        }
    }

    component Leaf: Item {
        id: leaf
        property bool byGame: false
        property int n: -1
        readonly property bool ready: loader.status === Loader.Ready
        readonly property Item rows: loader.item
        readonly property real here: hold.here
        readonly property real room: Math.round(120 * Theme.density) / Theme.density
        function put(what, which) { n = -1; byGame = what; loader.asynchronous = !!stage.now; n = which; }
        onReadyChanged: if (ready && stage.next === leaf) stage.swap()

        // As Folds and Cascade know a page.
        readonly property real at: 0
        property bool carried: false
        readonly property var parts: carried && rows ? page.measure(rows, 0) : { ends: [], faces: [] }
        property bool coming: false
        property point from
        property real span: 0 // as tall as the page before it, while its surfaces may still be
        readonly property bool readable: hold.here > 0.75 && (!coming || since.time > 0.2)
        readonly property bool busy: coming || hold.moving || stage.now === leaf && sheets.moving && !App.reduced
        onBusyChanged: { carried = busy; if (!busy) span = 0; }
        Clock { id: since; end: App.reduced ? 0.1 : 1.3; onDone: leaf.coming = false }
        function come(x, old) {
            if (!old) { hold.put(0, 0, 0); sheets.page = leaf; return; }
            const seen = hold.shown && hold.here < 1; // turned round before it was gone
            span = Math.max(rows.height, old.rows.height, tall.value);
            sheets.go(leaf, x, 0);
            if (seen) { hold.arrive(x, 0, 0.36, 0.5); return; }
            hold.put(0, 0, 0);
            from = Qt.point(App.reduced ? 0 : x, 0);
            // The old rows set off first. Going through the pages quickly there is always something to read.
            since.start(App.reduced ? 0 : old.readable ? -0.03 : 0.06);
            coming = true;
        }
        function go(x) { hold.leave(x, 0, App.reduced ? 0.12 : coming && !readable ? 0.2 : 0.36); }

        x: -room
        width: stage.width + 2 * room
        height: Math.max(span, rows ? rows.height : 0)
        z: stage.now === leaf ? 0 : -1
        enabled: stage.now === leaf
        visible: enabled || hold.shown
        layer.enabled: busy && visible
        layer.smooth: true
        layer.mipmap: App.rich && !App.reduced
        layer.textureSize: Theme.pixels(width, height)
        layer.effect: Cascade {
            carry: hold; folds: sheets; leaving: stage.now !== leaf; room: leaf.room; slow: stage.slow
            parts: leaf.parts; time: leaf.coming ? since.time : 1e3; from: leaf.from
        }
        Carry { id: hold; deep: 0.025; soft: 9; Component.onCompleted: put(0, 0, 1) }
        Loader {
            id: loader
            x: leaf.room
            width: stage.width
            active: leaf.n >= 0
            sourceComponent: leaf.byGame ? games : days
        }
        Component { id: days; Days { n: leaf.n } }
        Component { id: games; Games { n: leaf.n } }
    }
    component Days: Column {
        id: some
        property int n: 0
        readonly property var from: page.dayPages[n] ?? []
        spacing: 40
        Repeater {
            model: some.from.length
            Group {
                id: day
                required property int index
                readonly property var about: some.from[index] ?? ({ title: "", time: "", games: [] })
                title: about.title
                aside: about.time
                Repeater {
                    model: day.about.games.length
                    Column {
                        id: unit
                        required property int index
                        readonly property var about: day.about.games[index] ?? page.none
                        readonly property bool several: about.parts.length > 1
                        readonly property bool open: several && page.open === about.id
                        readonly property var game: App.model.gameTitled(about.title)
                        width: parent.width
                        Line {
                            id: line
                            about: unit.about
                            says: unit.several ? page.count(unit.about.parts.length) : unit.about.when
                            mark: unit.several ? "caret-down" : unit.game.valid ? "caret-right" : ""
                            told: !mark
                            turned: fold.value
                            height: tallness + (times.height + 24) * fold.value
                            onClicked: {
                                if (unit.several) page.open = unit.open ? "" : unit.about.id;
                                else Nav.openGame(unit.game, "");
                            }
                            Spring { id: fold; to: unit.open ? 1 : 0; response: App.reduced ? 0.09 : 0.4; damping: 0.9; near: 0.002 }
                            Item {
                                parent: line
                                anchors.fill: parent
                                clip: true
                                visible: fold.value > 0.01
                                opacity: Math.max(0, Math.min(1, fold.value * 1.6 - 0.6))
                                Grid {
                                    id: times
                                    x: line.inset
                                    y: line.tallness
                                    columns: 3
                                    columnSpacing: 56
                                    rowSpacing: 8
                                    Repeater {
                                        model: fold.value > 0.01 || unit.open ? unit.about.parts : []
                                        Row {
                                            required property var modelData
                                            spacing: 14
                                            Words { text: parent.modelData[0]; size: Theme.detail; weight: Font.DemiBold; color: line.ink; font.features: ({ "tnum": 1 }) }
                                            Words { text: parent.modelData[1]; size: Theme.detail; color: line.inkSoft }
                                        }
                                    }
                                }
                            }
                        }
                        Entry { visible: unit.open && unit.game.valid; title: "Open " + unit.about.title; chevron: true; onClicked: Nav.openGame(unit.game, "") }
                    }
                }
            }
        }
    }
    component Games: Column {
        id: most
        property int n: 0
        readonly property var from: page.all.slice(n * page.per, (n + 1) * page.per)
        Group {
            title: "All Time"
            Repeater {
                model: most.from.length
                Line {
                    id: total
                    required property int index
                    readonly property var game: App.model.gameTitled(about.title)
                    about: most.from[index] ?? page.none
                    says: page.count(about.count)
                    share: about.share
                    mark: game.valid ? "caret-right" : ""
                    told: !mark
                    onClicked: Nav.openGame(game, "")
                }
            }
        }
    }

    // A game: its art, what there is to say about it, and how long it was played.
    component Line: Entry {
        id: row
        property var about
        property string says
        property real share: -1  // of the most played one's time, as a bar
        property string mark
        property real turned: 0  // the mark, from down to up
        label: about.title + ", " + about.time + ", " + says
        readonly property real tallness: 112
        readonly property real inset: 172
        height: tallness
        Item {
            parent: row
            width: parent.width
            height: row.tallness
            Thumb { x: 20; y: 20; width: 128; height: 72; radius: 14; source: row.about.art }
            Column {
                x: row.inset
                anchors.verticalCenter: parent.verticalCenter
                width: time.x - x - 30
                spacing: row.share < 0 ? 4 : 10
                Words { width: parent.width; text: row.about.title; color: row.ink; weight: row.lit ? Font.DemiBold : Font.Medium }
                Row {
                    width: parent.width
                    spacing: 16
                    Rectangle {
                        visible: row.share >= 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 420
                        height: 6
                        radius: 3
                        color: Qt.alpha(row.ink, 0.14)
                        Rectangle { width: Math.max(8, parent.width * row.share); height: 6; radius: 3; color: Qt.alpha(row.ink, 0.7) }
                    }
                    Words { text: row.says; size: Theme.detail; color: row.inkSoft }
                }
            }
            Words { id: time; anchors.right: parent.right; anchors.rightMargin: 74; anchors.verticalCenter: parent.verticalCenter; text: row.about.time; color: row.ink; weight: Font.DemiBold; font.features: ({ "tnum": 1 }) }
            Icon { visible: name !== ""; anchors.right: parent.right; anchors.rightMargin: 28; anchors.verticalCenter: parent.verticalCenter; name: row.mark; size: 24; color: row.inkSoft; transform: Scale { origin.y: 12; yScale: 1 - 2 * row.turned } }
        }
    }
    component Figure: Column {
        property string value
        property string label
        spacing: 4
        Words { text: parent.value; size: 52; weight: Font.Bold }
        Words { text: parent.label; size: Theme.detail; weight: Font.Medium; color: Theme.tertiary }
    }
    component Thumb: Rectangle {
        id: thumb
        property url source
        color: Theme.placeholder
        Art { anchors.fill: parent; source: thumb.source; radius: thumb.radius }
    }
}
