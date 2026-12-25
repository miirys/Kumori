import QtQuick
import Kumori

Item {
    id: home
    property bool current: true
    property alias at: view.at
    readonly property var app: App.model
    readonly property var hero: app.hero
    readonly property bool ready: !app.empty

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
            height: Theme.h - 280

            // The banner's picture fills the window from the top, just as the game's page draws it,
            // so opening the page moves nothing. It steps back while another game is looked at.
            HeroArt { width: parent.width; height: Theme.h; game: home.hero }

            Column {
                x: Theme.safeX
                width: 880
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Theme.medium
                spacing: Theme.medium
                Words { visible: home.app.heroRunning; text: "Still running"; size: Theme.callout - 2; weight: Font.DemiBold; color: Theme.secondary }
                Words {
                    width: parent.width
                    text: home.hero.valid ? home.hero.title : "A game on another device"
                    size: Theme.hero
                    weight: Font.Bold
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    lineHeight: 0.98
                    Accessible.role: Accessible.Heading
                }
                Words { visible: text !== ""; text: home.hero.line; size: Theme.detail; weight: Font.Medium; color: Theme.secondary }
                Row {
                    spacing: 20
                    topPadding: Theme.small
                    Action {
                        id: play
                        landing: true
                        icon: "play"
                        text: home.app.heroRunning ? "Resume" : "Play"
                        minimum: 200
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: App.player.play(home.hero)
                    }
                    Action {
                        visible: home.hero.valid
                        icon: "info"
                        text: "Details"
                        onActiveFocusChanged: if (activeFocus) banner.show()
                        onClicked: Nav.openGame(home.hero, "hero|" + home.hero.id)
                    }
                    Action {
                        visible: home.app.heroRunning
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
            HoverHandler { onHoveredChanged: if (hovered && !Nav.scrolling && home.hero.valid && view.at < 10) Nav.backdrop = home.hero }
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
            Loader {
                id: slot
                required property int index
                required property string title
                required property var games
                width: view.width
                height: 45 + Theme.group + Math.round(Math.floor((view.width - 2 * Theme.safeX - 36 * (columns - 1)) / columns) * 1.5) + Theme.clearance + Theme.section
                readonly property int columns: Math.max(5, Math.round((view.width - 2 * Theme.safeX + 36) / 256))
                readonly property real onPage: y - view.at
                active: onPage < Theme.h * 2 && onPage + height > -Theme.h
                visible: onPage < Theme.h && onPage + height > 0 || item && item.activeFocus
                sourceComponent: Item {
                    Shelf {
                        width: parent.width
                        title: slot.title
                        games: slot.games
                        place: "home" + slot.index
                        page: view
                    }
                }
            }
        }
    }
    onHeroChanged: if (hero.valid && (!Nav.backdrop || view.at < 10)) Nav.backdrop = hero
    Component.onCompleted: if (hero.valid && !Nav.backdrop) Nav.backdrop = hero
}
