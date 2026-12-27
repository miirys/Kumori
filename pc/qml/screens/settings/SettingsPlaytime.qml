import QtQuick
import Kumori

// What has been played on GeForce NOW, on every device: the month at a glance, then the sessions
// a page at a time, or the games by hours.
PanePage {
    id: page
    title: "Playtime"
    property bool byGame: false
    property int at1: 0
    property int at2: 0
    property string open
    readonly property int per: 6
    readonly property var all: byGame ? App.model.playedGames : App.model.playedSessions
    readonly property int pages: Math.max(1, Math.ceil(all.length / per))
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
                Figure { value: page.sum.used; label: "played in the last 30 days" }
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
                        Thumb { source: top.modelData.art; width: 72; height: 40; radius: 8 }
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
    Segments {
        each: 200
        landing: true
        options: [{ value: false, text: "Sessions" }, { value: true, text: "By Game" }]
        value: page.byGame
        onPicked: v => { page.byGame = v; page.open = ""; }
    }
    Group {
        title: page.byGame ? "All Time" : page.all.length ? page.count(page.all.length) : "Sessions"
        Words { visible: page.all.length === 0; x: 28; height: 80; verticalAlignment: Text.AlignVCenter; text: !App.model.historyChecked ? "Loading your play history\u2026" : page.byGame ? "No games played yet" : "No sessions yet"; color: Theme.secondary }
        Repeater {
            model: page.all.slice(page.now * page.per, (page.now + 1) * page.per)
            Column {
                id: unit
                required property var modelData
                required property int index
                readonly property bool open: !page.byGame && page.open === modelData.id
                readonly property var game: open ? App.model.gameTitled(modelData.title) : null
                width: parent.width
                Entry {
                    id: line
                    width: parent.width
                    label: unit.modelData.title + ", " + unit.modelData.time
                    height: 104 + (page.byGame ? 0 : 92 * fold.value)
                    onClicked: {
                        if (page.byGame) Nav.openGame(App.model.gameTitled(unit.modelData.title), "");
                        else page.open = unit.open ? "" : unit.modelData.id;
                    }
                    Spring { id: fold; to: unit.open ? 1 : 0; response: App.reduced ? 0.09 : 0.4; damping: 0.9; near: 0.002 }
                    Item {
                        parent: line
                        anchors.fill: parent
                        clip: fold.value > 0.001 && fold.value < 0.999
                        Thumb { x: 28; y: 25; width: 96; height: 54; radius: 10; source: unit.modelData.art }
                        Column {
                            x: 146
                            y: 52 - height / 2
                            width: parent.width - x - 28 - time.width - 60
                            spacing: page.byGame ? 10 : 2
                            Words { width: parent.width; text: unit.modelData.title; color: line.ink; weight: line.lit ? Font.DemiBold : Font.Medium }
                            Words { visible: !page.byGame; text: unit.modelData.date ?? ""; size: Theme.detail; color: line.inkSoft }
                            Row {
                                visible: page.byGame
                                spacing: 16
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 420
                                    height: 6
                                    radius: 3
                                    color: Qt.alpha(line.ink, 0.14)
                                    Rectangle { width: Math.max(8, parent.width * (unit.modelData.share ?? 0)); height: 6; radius: 3; color: Qt.alpha(line.ink, 0.7) }
                                }
                                Words { text: page.byGame ? page.count(unit.modelData.count) : ""; size: Theme.detail; color: line.inkSoft }
                            }
                        }
                        Words { id: time; anchors.right: parent.right; anchors.rightMargin: page.byGame ? 28 : 74; y: 52 - height / 2; text: unit.modelData.time; color: line.inkSoft }
                        Icon { visible: !page.byGame; anchors.right: parent.right; anchors.rightMargin: 28; y: 52 - height / 2; name: "caret-down"; size: 24; color: line.inkSoft; transform: Scale { origin.y: 12; yScale: 1 - 2 * fold.value } }
                        Row {
                            x: 146
                            y: 100
                            spacing: 36
                            visible: fold.value > 0.01
                            opacity: Math.max(0, Math.min(1, fold.value * 1.6 - 0.6))
                            Repeater {
                                model: page.byGame ? [] : unit.modelData.about
                                Column {
                                    required property var modelData
                                    spacing: 2
                                    Words { text: parent.modelData[0]; size: Theme.detail; weight: Font.DemiBold; color: line.inkSoft }
                                    Words { text: parent.modelData[1]; size: 27; weight: Font.DemiBold; color: line.ink }
                                }
                            }
                        }
                    }
                }
                Entry { visible: unit.open && !!unit.game && unit.game.valid; title: "Open " + unit.modelData.title; chevron: true; onClicked: Nav.openGame(unit.game, "") }
            }
        }
    }
    Row {
        visible: page.pages > 1
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 22
        Action { icon: "caret-left"; label: "Previous page"; height: 64; landing: page.now >= page.pages - 1; opacity: page.now === 0 ? 0.4 : 1; onClicked: page.turn(-1) }
        Words { width: 140; height: 64; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; text: (page.now + 1) + " of " + page.pages; weight: Font.DemiBold; color: Theme.secondary }
        Action { icon: "caret-right"; label: "Next page"; height: 64; landing: page.now < page.pages - 1; opacity: page.now >= page.pages - 1 ? 0.4 : 1; onClicked: page.turn(1) }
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
