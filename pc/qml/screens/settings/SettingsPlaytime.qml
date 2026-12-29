import QtQuick
import Kumori

// The month at a glance, which counts every device, then what was played by day or by game, which is
// what was written down here, or on every device once NVIDIA's own list is in. The two are never mixed.
// Everything that changes does so inside its card, which follows it in height and shows nothing beyond.
PanePage {
    id: page
    title: "Playtime"
    changing: card.moving || room.moving
    property bool byGame: false
    property int week: 0        // from the newest
    property string day         // the one picked, or none for the last one played in that week
    property string open        // the game whose sessions are shown
    property int most: 8        // how many games are listed
    readonly property var none: ({ id: "", title: "", time: "", when: "", art: "", parts: [], count: 0, share: 0 })
    readonly property var nobody: ({ id: "", title: "", time: "", most: 0, days: [] })
    readonly property string list: App.model.accountHistory
    Component.onCompleted: App.model.readAccountHistory()
    // NVIDIA's list can take its time, or never come. After a while what there is has to do.
    property bool waited: false
    readonly property bool waits: list === "reading" || !App.model.historyChecked
    onWaitsChanged: waited = false
    Timer { interval: 10000; running: page.waits && !page.waited; onTriggered: page.waited = true }

    readonly property var sum: { App.model.playedGames; App.model.timeLeft; page.list; return App.model.playSummary(); }
    readonly property var all: App.model.playedGames
    readonly property var weeks: App.model.playedWeeks
    readonly property int nth: Math.max(0, Math.min(week, weeks.length - 1))
    readonly property var seven: weeks[nth] ?? nobody
    readonly property int picked: {
        const days = seven.days, i = days.findIndex(d => d.id === day && d.seconds > 0);
        return i >= 0 ? i : lastOf(days);
    }
    function lastOf(days) { for (let i = days.length - 1; i >= 0; --i) if (days[i].seconds > 0) return i; return -1; }
    // To the next day that was played, also in another week.
    function step(by) {
        for (let i = picked + by; i >= 0 && i < 7; i += by) if (seven.days[i].seconds > 0) { pick(nth, i); return true; }
        return turn(-by, by > 0);
    }
    function turn(by, early) {
        const to = weeks[nth + by];
        if (!to) return false;
        pick(nth + by, early ? to.days.findIndex(d => d.seconds > 0) : lastOf(to.days));
        return true;
    }
    function pick(which, i) { open = ""; week = which; day = weeks[which].days[i].id; }
    function count(n) { return n === 1 ? "1 session" : n.toLocaleString(Qt.locale(), "f", 0) + " sessions"; }

    // ---- The month ----
    Rectangle {
        width: parent.width
        height: glance.height + 56
        radius: Theme.panelRadius
        color: "#13ffffff"
        Column {
            id: glance
            readonly property bool metered: page.sum.month !== undefined
            x: 28
            y: 28
            width: parent.width - 56
            spacing: 18
            Item {
                width: parent.width
                height: big.height
                Words { id: big; text: glance.metered ? page.sum.month : page.sum.used; size: 52; weight: Font.Bold; font.features: ({ "tnum": 1 }) }
                Words { x: big.width + 16; anchors.baseline: big.baseline; text: glance.metered ? "played this month" : "played in the last 30 days"; size: Theme.caption; weight: Font.Medium; color: Theme.secondary }
                Row {
                    visible: App.model.unlimited || App.model.timeLeft !== ""
                    anchors.right: parent.right
                    anchors.baseline: big.baseline
                    baselineOffset: left.baselineOffset
                    spacing: 12
                    Words { id: left; text: App.model.unlimited ? "Unlimited" : App.model.timeLeft; weight: Font.DemiBold; font.features: ({ "tnum": 1 }) }
                    Words { anchors.baseline: left.baseline; text: App.model.unlimited ? "playtime" : glance.metered ? "left of " + page.sum.all : "left"; size: Theme.caption; weight: Font.Medium; color: Theme.tertiary }
                }
            }
            Rectangle {
                visible: glance.metered
                width: parent.width
                height: 8
                radius: 4
                color: "#1affffff"
                Rectangle {
                    width: Math.max(8, parent.width * filled.value)
                    height: parent.height
                    radius: 4
                    color: "#d9ffffff"
                    Spring { id: filled; to: page.sum.share ?? 0; response: App.reduced ? 0.09 : 0.7; damping: 1; near: 0.0005 }
                }
            }
            // Said once: here only where the list below is about something else.
            Words { visible: !glance.metered || !page.sum.whole; text: glance.metered || page.sum.whole ? "On all your devices" : "On this PC"; size: Theme.detail; color: Theme.tertiary }
        }
    }

    // ---- NVIDIA's own list ----
    Loader {
        id: signing
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: false
        property string from
        function begin() { from = page.list; active = true; }
        z: 100
        source: active ? "qrc:/qt/qml/Kumori/AccountSheet.qml" : ""
        Connections { target: signing.item; function onClosed() { signing.active = false; } }
    }
    // The row makes room for itself and gives it back, so that nothing under it jumps.
    Item {
        id: top
        readonly property Item lays: top
        readonly property bool listed: page.all.length > 0
        visible: listed || room.value > 0
        width: parent.width
        height: room.value * asks.height + (listed ? room.value * 40 + tabs.height : 0)
        Spring {
            id: room
            to: account.now ? 1 : 0
            response: App.reduced ? 0.09 : 0.42
            damping: 1
            bounded: true
            near: 0.002
            Component.onCompleted: snap(to)
        }
        Group {
            id: asks
            visible: room.value > 0
            enabled: account.now !== undefined
            opacity: Math.max(0, 3 * room.value - 2) // gone before what comes up reaches it
            Entry {
                id: account
                readonly property var now: ({
                    "missing": ["NVIDIA sign-in isn\u2019t set up on this PC", "It adds what you played on your other devices, and needs a small helper", "How to Add It"],
                    "sign-in": ["Add playtime from your other devices", "Sign in with NVIDIA once", "Sign In"],
                    "expired": ["Your NVIDIA sign-in has expired", "Sign in again to keep playtime from your other devices up to date", "Sign In"],
                    "error": ["NVIDIA Playtime", "Can\u2019t reach NVIDIA", "Try Again"],
                    "broken": ["NVIDIA Playtime", "The sign-in didn\u2019t start", "Try Again"],
                    "reading": page.waited ? ["NVIDIA Playtime", "NVIDIA hasn\u2019t answered yet", "Try Again"] : undefined
                })[signing.active ? signing.from : page.list] // under the sign-in it stays as it was
                property var about: ["", "", ""]
                onNowChanged: if (now) about = now; else if (activeFocus && !App.mouse) App.enter(tabs)
                Component.onCompleted: if (now) about = now
                title: about[0]
                detail: about[1]
                value: about[2]
                chevron: true
                onClicked: page.list === "missing" ? App.openLink("https://github.com/miirys/Kumori#install") : signing.begin()
            }
        }

        // ---- What was played ----
        Segments {
            id: tabs
            visible: top.listed
            y: top.height - height
            each: 200
            landing: true
            options: [{ value: false, text: "By Day" }, { value: true, text: "By Game" }]
            value: page.byGame
            onPicked: v => { page.byGame = v; page.open = ""; page.most = 8; }
        }
        Words { visible: top.listed; anchors.right: parent.right; anchors.rightMargin: 28; anchors.verticalCenter: tabs.verticalCenter; text: page.sum.whole ? "On all your devices" : "On this PC"; size: Theme.caption; weight: Font.DemiBold; color: Theme.tertiary }
    }
    Group {
        visible: page.all.length === 0
        Words { x: 28; height: 80; verticalAlignment: Text.AlignVCenter; text: page.waits && !page.waited ? "Loading your play history\u2026" : page.sum.whole ? "Nothing played yet" : "Nothing played on this PC yet"; color: Theme.secondary }
    }
    Group {
        visible: page.all.length > 0
        Tray {
            id: card
            readonly property bool moving: resizing || inner
            property bool inner: false // the day in it is changing, or a game unfolds
            wanted: page.byGame ? "games" : "days"
            way: page.byGame ? 1 : -1
            what: shown === "games" ? games : days
        }
    }
    Component { id: days; Days {} }
    Component { id: games; Games {} }

    // Holds one thing at a time. For another it goes faint, the other comes up in its place, and the
    // height follows. Asked again on the way it only changes what comes, so it can be hurried.
    component Tray: Item {
        id: tray
        property string wanted
        property string shown
        property int way: 1
        property Component what
        property bool resizing: false
        readonly property Item item: loader.item
        readonly property real goal: loader.height
        function resize() { resizing = true; tall.to = goal; if (!tall.moving) resizing = false; }
        onGoalChanged: if (resizing) tall.to = goal; else tall.snap(goal)
        Component.onCompleted: { shown = wanted; tall.snap(goal); }
        onWantedChanged: if (shown !== "" && there.to === 1) there.to = shown === wanted ? 1 : 0; else if (shown === wanted) there.to = 1
        function change() { if (shown === wanted || there.to !== 0) return; resizing = true; shown = wanted; tall.to = goal; there.to = 1; if (!tall.moving) resizing = false; }
        width: parent ? parent.width : 0
        height: tall.value
        clip: tall.moving || there.moving
        Spring { id: tall; response: App.reduced ? 0.09 : 0.42; damping: 1; bounded: true; near: 0.3; onMovingChanged: if (!moving) tray.resizing = false }
        Spring { id: there; to: 1; response: App.reduced ? 0.09 : to ? 0.36 : 0.16; damping: 1; bounded: true; near: 0.01; onValueChanged: if (to === 0 && value < 0.04) tray.change(); Component.onCompleted: snap(1) }
        Loader {
            id: loader
            x: App.reduced ? 0 : 22 * tray.way * (there.to ? 1 - there.value : there.value - 1)
            width: parent.width
            opacity: there.value
            enabled: there.to === 1
            sourceComponent: tray.what
        }
    }

    component Days: Column {
        id: by
        Item {
            width: parent.width
            height: 84
            Words { id: name; x: 28; anchors.verticalCenter: parent.verticalCenter; text: page.seven.title; weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Words { x: name.x + name.width + 18; anchors.baseline: name.baseline; text: page.seven.time; color: Theme.tertiary; font.features: ({ "tnum": 1 }) }
            Row {
                visible: page.weeks.length > 1
                anchors.right: parent.right
                anchors.rightMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Turner { icon: "caret-left"; label: "Earlier"; can: page.nth < page.weeks.length - 1; onClicked: page.turn(1, false) }
                Turner { icon: "caret-right"; label: "Later"; can: page.nth > 0; onClicked: page.turn(-1, false) }
            }
        }
        Press {
            id: chart
            readonly property real one: (width - 40) / 7
            readonly property int at: hovered && App.mouse ? Math.max(0, Math.min(6, Math.floor((pointer.position.x - 20) / one))) : -1
            readonly property bool byKeys: lit && !App.mouse
            width: parent.width
            height: 252
            label: [page.seven.title, page.seven.days[page.picked]?.title, page.seven.days[page.picked]?.time].filter(s => s).join(", ")
            Keys.onLeftPressed: e => { e.accepted = page.step(-1); }
            Keys.onRightPressed: e => { page.step(1); e.accepted = true; }
            onClicked: if (at >= 0 && at !== page.picked && page.seven.days[at].seconds > 0) page.pick(page.nth, at)
            // The day it shows. It glides from one to the next and never leaves the seven.
            Rectangle {
                x: 20 + chart.one * mark.value + 6
                width: chart.one - 12
                height: parent.height - 8
                radius: 18
                color: Qt.rgba(1, 1, 1, 0.075 + 0.09 * held.value)
                visible: page.picked >= 0
                Spring { id: mark; to: Math.max(0, page.picked); response: App.reduced ? 0.09 : 0.32; damping: 1; near: 0.001; Component.onCompleted: snap(to) }
                Spring { id: held; to: chart.byKeys ? 1 : 0; response: 0.2; damping: 1 }
            }
            Repeater {
                model: 7
                Item {
                    id: column
                    required property int index
                    readonly property var about: page.seven.days[index] ?? ({ seconds: 0, short: "" })
                    readonly property bool played: about.seconds > 0
                    readonly property bool now: index === page.picked
                    // At least an hour high, or a few minutes would look like a long night.
                    readonly property real tall: played ? Math.max(12, 132 * about.seconds / Math.max(3600, page.seven.most)) : 4
                    readonly property real lively: Math.max(now ? 1 : 0, hot.value)
                    x: 20 + index * chart.one
                    width: chart.one
                    height: chart.height - 8
                    Spring { id: high; to: column.tall; response: App.reduced ? 0.09 : 0.46; damping: 1; bounded: true; near: 0.2; Component.onCompleted: snap(to) }
                    Spring { id: on; to: column.now ? 1 : 0; response: App.reduced ? 0.09 : 0.28; damping: 1; Component.onCompleted: snap(to) }
                    Spring { id: hot; to: chart.at === column.index && column.played ? 1 : 0; response: App.reduced ? 0.09 : 0.2; damping: 1 }
                    Words {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: bar.y - height - 8
                        visible: opacity > 0.01
                        opacity: Math.max(on.value, hot.value)
                        width: Math.min(implicitWidth, parent.width - 16)
                        text: column.about.time ?? ""
                        size: Theme.detail
                        weight: Font.DemiBold
                        font.features: ({ "tnum": 1 })
                    }
                    Rectangle {
                        id: bar
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 192 - height
                        width: Math.min(84, chart.one * 0.42)
                        height: high.value
                        radius: Math.min(12, height / 2)
                        color: Qt.rgba(1, 1, 1, column.played ? 0.26 + 0.18 * hot.value * (1 - on.value) + 0.64 * on.value : 0.1)
                    }
                    Words {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 202
                        text: column.about.short
                        size: Theme.detail
                        weight: Font.Medium
                        color: Theme.mix(column.played ? Theme.secondary : Theme.tertiary, Theme.primary, Math.max(on.value, hot.value))
                        opacity: column.played ? 1 : 0.6
                    }
                }
            }
        }
        Tray {
            id: games
            readonly property int number: Number(page.seven.days[page.picked]?.id.replace(/-/g, "") ?? 0)
            property int last: 0
            wanted: String(number)
            onNumberChanged: { way = number > last ? 1 : -1; last = number; }
            what: Component { Day { which: games.shown } }
            Binding { target: card; property: "inner"; value: games.resizing || games.item?.unfolding === true }
        }
    }

    component Day: Column {
        id: one
        property string which
        // The one it was made for, also while the page is on to another.
        readonly property var about: {
            for (const w of page.weeks) for (const d of w.days) if (d.seconds > 0 && d.id.replace(/-/g, "") === which) return d;
            return { title: "", time: "", games: [] };
        }
        property int folding: 0
        readonly property bool unfolding: folding > 0
        Item {
            width: parent.width
            height: 72
            Rectangle { x: 28; width: parent.width - 56; height: 1 / Math.min(1, Theme.density); color: "#14ffffff" }
            Words { x: 28; anchors.verticalCenter: parent.verticalCenter; text: one.about.title; size: Theme.caption; weight: Font.DemiBold; color: Theme.tertiary; Accessible.role: Accessible.Heading }
        }
        Repeater {
            model: one.about.games.length
            Column {
                id: unit
                required property int index
                readonly property var about: one.about.games[index] ?? page.none
                readonly property bool several: about.parts.length > 1
                readonly property bool open: several && page.open === about.id
                readonly property var game: App.model.gameTitled(about.title)
                width: parent.width
                Line {
                    about: unit.about
                    says: unit.several ? page.count(unit.about.parts.length) : unit.about.when
                    mark: unit.several ? "caret-down" : unit.game.valid ? "caret-right" : ""
                    told: !mark
                    turned: fold.value
                    onClicked: {
                        if (unit.several) page.open = unit.open ? "" : unit.about.id;
                        else Nav.openGame(unit.game, "");
                    }
                }
                Item {
                    width: parent.width
                    height: inside.height * fold.value
                    visible: fold.value > 0
                    clip: true
                    Spring { id: fold; to: unit.open ? 1 : 0; response: App.reduced ? 0.09 : 0.38; damping: 1; bounded: true; near: 0.002; onMovingChanged: { one.folding += moving ? 1 : -1; if (!moving && unit.open) page.reveal(unit, 0, 24); } }
                    Component.onDestruction: if (fold.moving) one.folding--
                    Column {
                        id: inside
                        width: parent.width
                        opacity: Math.max(0, Math.min(1, fold.value * 1.5 - 0.5))
                        bottomPadding: 8
                        Flow {
                            x: 172
                            width: parent.width - 172 - 28
                            spacing: 12
                            bottomPadding: 14
                            Repeater {
                                model: parent.visible ? unit.about.parts : []
                                Rectangle {
                                    required property var modelData
                                    width: times.width + 36
                                    height: 48
                                    radius: 24
                                    color: "#12ffffff"
                                    Row {
                                        id: times
                                        anchors.centerIn: parent
                                        spacing: 12
                                        Words { text: modelData[0]; size: Theme.detail; weight: Font.DemiBold; font.features: ({ "tnum": 1 }) }
                                        Words { text: modelData[1]; size: Theme.detail; color: Theme.tertiary; font.features: ({ "tnum": 1 }) }
                                    }
                                }
                            }
                        }
                        Entry { visible: unit.game.valid; enabled: unit.open; title: "Open " + unit.about.title; chevron: true; onClicked: Nav.openGame(unit.game, "") }
                    }
                }
            }
        }
    }

    component Games: Column {
        Repeater {
            id: rows
            model: Places { count: Math.min(page.all.length, page.most) }
            Line {
                required property int index
                readonly property var game: App.model.gameTitled(about.title)
                about: page.all[index] ?? page.none
                says: page.count(about.count)
                share: about.share
                mark: game.valid ? "caret-right" : ""
                told: !mark
                onClicked: Nav.openGame(game, "")
            }
        }
        Entry {
            visible: page.all.length > page.most
            title: "Show More"
            value: (page.all.length - page.most) + " more"
            // The keys go on with the first of the new ones, since this may be gone.
            onClicked: { const at = page.most; page.most += 12; card.resize(); if (!App.mouse) Qt.callLater(() => rows.itemAt(at)?.forceActiveFocus(Qt.OtherFocusReason)); }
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
        height: 112
        Item {
            parent: row
            anchors.fill: parent
            Rectangle {
                x: 28; y: 20
                width: 128; height: 72
                radius: 14
                color: Theme.placeholder
                Art { anchors.fill: parent; source: row.about.art; radius: 14 }
            }
            Column {
                x: 180
                anchors.verticalCenter: parent.verticalCenter
                width: time.x - x - 30
                spacing: row.share < 0 ? 4 : 10
                Words { width: parent.width; text: row.about.title; color: row.ink; weight: row.lit || row.marked ? Font.DemiBold : Font.Medium }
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
                        Rectangle { width: Math.max(6, parent.width * Math.min(1, row.share)); height: 6; radius: 3; color: Qt.alpha(row.ink, 0.7) }
                    }
                    Words { text: row.says; size: Theme.detail; color: row.inkSoft }
                }
            }
            Words { id: time; anchors.right: parent.right; anchors.rightMargin: 74; anchors.verticalCenter: parent.verticalCenter; text: row.about.time; color: row.ink; weight: Font.DemiBold; font.features: ({ "tnum": 1 }) }
            Icon { visible: name !== ""; anchors.right: parent.right; anchors.rightMargin: 28; anchors.verticalCenter: parent.verticalCenter; name: row.mark; size: 24; color: row.inkSoft; transform: Scale { origin.y: 12; yScale: 1 - 2 * row.turned } }
        }
    }
    component Turner: Press {
        id: turner
        property string icon
        property bool can: true
        width: 56
        height: 56
        activeFocusOnTab: false // the arrows go past the end of a week by themselves
        followsPointer: false
        enabled: can
        opacity: can ? 1 : 0.3
        Rectangle { anchors.fill: parent; radius: height / 2; color: turner.hovered && turner.can ? "#2effffff" : "#14ffffff"; Behavior on color { ColorAnimation { duration: 110 } } }
        Icon { anchors.centerIn: parent; name: turner.icon; size: 26 }
    }
}
