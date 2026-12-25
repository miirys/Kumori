import QtQuick
import Kumori

Item {
    id: home
    property bool current: true
    property alias at: view.at
    readonly property var app: App.model
    readonly property var hero: app.hero
    readonly property bool ready: !app.empty
    readonly property int columns: Math.max(5, Math.round((view.width - 2 * Theme.safeX + 36) / 256))
    readonly property real shelfHeight: 45 + Theme.group + Math.round(Math.floor((view.width - 2 * Theme.safeX - 36 * (columns - 1)) / columns) * 1.5) + Theme.clearance + Theme.section

    function toTop() { view.scrollTo(0); }
    function first() { if (ready) play.forceActiveFocus(); else App.enter(home); }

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
            height: Theme.h - Theme.peek(home.shelfHeight + Theme.medium)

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
            // The page takes the name, the line under it and Play along from where they are here, so
            // these are not drawn while it does. The rest makes way.
            readonly property bool opening: Nav.motion !== null && Nav.motion.artVisible && Nav.motion.sinks && Nav.motion.source === "hero|" + home.hero.id && !App.reduced
            readonly property real taken: opening ? 0 : 1
            readonly property real aside: opening ? Math.max(0, 1 - Nav.motion.grow * 5) : 1
            function frames(id) {
                if (id !== home.hero.id) return null;
                const t = name.mapToItem(Nav.scopeRoot, 0, 0), p = play.mapToItem(Nav.scopeRoot, play.width / 2, play.height / 2);
                return { x: t.x, y: t.y, scroll: view.at, play: Qt.rect(p.x - play.width / 2, p.y - play.height / 2, play.width, play.height) };
            }
            Component.onCompleted: Nav.banner = banner
            Component.onDestruction: if (Nav.banner === banner) Nav.banner = null

            Column {
                x: Theme.safeX
                width: 880
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Theme.medium
                spacing: Theme.medium
                Words { visible: home.app.heroRunning; opacity: banner.aside; text: "Still running"; size: Theme.callout - 2; weight: Font.DemiBold; color: Theme.secondary }
                // The page's name at three quarters of its size, and otherwise the same.
                Words {
                    id: name
                    opacity: banner.taken
                    width: Math.min(1300, view.width - 2 * Theme.safeX) * 0.76
                    text: home.hero.valid ? home.hero.title : "A game on another device"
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
                Words { visible: text !== ""; opacity: banner.taken; text: home.hero.line; size: Theme.detail; weight: Font.Medium; color: Theme.secondary }
                Row {
                    spacing: 20
                    topPadding: Theme.small
                    Action {
                        id: play
                        opacity: banner.taken
                        landing: true
                        icon: "play"
                        text: home.app.heroRunning ? "Resume" : "Play"
                        minimum: 200
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: App.player.play(home.hero)
                    }
                    Action {
                        visible: home.hero.valid
                        opacity: banner.aside
                        icon: "info"
                        text: "Details"
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: Nav.openGame(home.hero, "hero|" + home.hero.id)
                    }
                    Action {
                        visible: home.app.heroRunning
                        opacity: banner.aside
                        icon: "stop"
                        text: "End Game"
                        danger: true
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: Nav.ask(home.hero.valid ? home.hero.title : "this game", () => App.player.quitRunning(home.hero))
                    }
                }
            }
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
                at: view.at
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
}
