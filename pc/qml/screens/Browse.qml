import QtQuick
import Kumori

// Everything there is when signed in: the four tabs, what is behind them, and an open game's page.
Item {
    id: browse
    property int tab: ["home", "library", "search", "settings"].indexOf(App.startPage.split("/")[0]) > 0 ? ["home", "library", "search", "settings"].indexOf(App.startPage.split("/")[0]) : 0
    property int before: tab
    property var game: null
    readonly property Item page: pages.count > tab && pages.itemAt(tab) ? pages.itemAt(tab).item : null
    readonly property bool settings: tab === 3

    Component.onCompleted: { Nav.motion = growth; Nav.push(browse); if (page) page.first(); openFromStart(); }
    Component.onDestruction: { Nav.pop(browse); Nav.motion = null; }

    function openFromStart() {
        const parts = App.startPage.split("/");
        if (parts[0] === "game") Nav.openGame(App.model.hero, "");
    }

    function choose(i, byHand) {
        if (i === tab) { if (byHand && page) page.toTop(); return; }
        tab = i;
        Nav.column = -1;
        Nav.scrolling = false;
        tabs.upward = true;
        if (byHand && page) page.first();
    }

    Connections {
        target: Nav
        function onGoTo(place) { if (place === "tabs") App.enter(tabs); else browse.choose(["home", "library", "search", "settings"].indexOf(place), true); }
        function onOpenGame(game, source) { browse.open(game, source); }
    }

    // How many of the pages have been made or are being made ahead of time.
    property int ahead: -1
    Timer {
        id: soon
        interval: 400
        running: App.model.loaded
        onTriggered: {
            if (growth.artVisible || App.player.active) { restart(); return; } // not while something moves
            while (browse.ahead < pages.count - 1) {
                browse.ahead++;
                if (pages.itemAt(browse.ahead).status !== Loader.Ready) return;
            }
        }
    }

    // ---- A game's page ----

    GameMotion { id: growth; onGone: browse.closed() }
    function open(g, source) {
        if (!g || !g.valid) return;
        if (gamePage.active) {
            // One still on its way out makes room at once.
            if (!gamePage.item.leaving) return;
            closed();
        }
        game = g;
        Nav.held = source;
        Nav.backdrop = g;
        const at = source && source.indexOf("hero|") !== 0 ? Nav.tile(source) : null;
        picture.tile = at || Qt.rect(0, 0, 0, 0);
        if (at) picture.tile = at;
        gamePage.active = true;
    }
    function closed() {
        gamePage.active = false;
        game = null;
        release.restart();
    }
    // Focus finds its way back to the tile before it may close.
    Timer {
        id: release
        interval: 60
        onTriggered: {
            if (gamePage.active) return;
            const t = Nav.tiles[Nav.held];
            if (t && t.back) t.back();
            Nav.held = "";
        }
    }

    Ambient { anchors.fill: parent; visible: !growth.covers && !light.solid; covered: growth.covers || browse.settings || App.player.active }
    SettingsLight { id: light; anchors.fill: parent; shown: browse.settings; covered: growth.covers || App.player.active; readonly property bool solid: ground >= 1 }

    Item {
        id: under
        anchors.fill: parent
        visible: !growth.covers
        focus: true

        Item {
            id: content
            anchors.fill: parent
 
            Repeater {
                id: pages
                model: ["Home", "Library", "Search", "SettingsPage"]
                // The page on show leaves before the next one comes, so two are never seen through
                // each other. Each fades as one picture, not piece by piece.
                Loader {
                    id: place
                    required property int index
                    required property string modelData
                    property bool seen: index === browse.tab
                    readonly property bool now: index === browse.tab
                    property real shown: 0
                    Component.onCompleted: shown = now ? 1 : 0
                    onNowChanged: {
                        if (now) { seen = true; away.stop(); come.restart(); }
                        else { come.stop(); away.restart(); }
                    }
                    SequentialAnimation {
                        id: come
                        PauseAnimation { duration: App.reduced ? 45 : 120 }
                        NumberAnimation { target: place; property: "shown"; to: 1; duration: App.reduced ? 45 : 300; easing.type: Easing.OutCubic }
                    }
                    NumberAnimation { id: away; target: place; property: "shown"; to: 0; duration: App.reduced ? 45 : 120; easing.type: Easing.InQuad }
                    opacity: shown
                    enabled: now
                    layer.enabled: shown > 0 && shown < 1
                    layer.textureSize: Theme.pixels(width, height)
                    anchors.fill: parent
                    // The other pages are made in small pieces once this one is up, so that going to
                    // one for the first time does not stop everything for a moment.
                    active: seen || index <= browse.ahead
                    asynchronous: !seen
                    onStatusChanged: if (status === Loader.Ready && index <= browse.ahead) soon.restart()
                    visible: now || shown > 0
                    source: modelData + ".qml"
                    Binding { target: item; property: "current"; value: now && !gamePage.active; when: item !== null }
                }
            }
        }

        // Up from the top of a page reaches the tabs; they step aside while the page is read.
        TabBar {
            id: tabs
            anchors.horizontalCenter: parent.horizontalCenter
            current: browse.tab
            z: 10
            readonly property bool near: edge.hovered && App.mouse
            property real last: 0
            property bool upward: true
            readonly property real at: browse.page && browse.page.at !== undefined ? browse.page.at : 0
            onAtChanged: { if (Math.abs(at - last) > 6) { upward = at < last; last = at; } }
            shown: at < 60 || upward && App.mouse || near || pointed && App.mouse || activeFocus
            onChosen: i => browse.choose(i, App.mouse)
            // Down lands on the category on show, never somewhere in its page.
            Keys.onDownPressed: e => { if (browse.settings && browse.page) browse.page.first(); else e.accepted = false; }
            Item {
                parent: under
                width: under.width
                height: 110
                HoverHandler { id: edge }
            }
        }
    }

    GameStage { id: picture; anchors.fill: parent; game: browse.game; motion: growth; visible: growth.artVisible && browse.game !== null }
    Loader {
        id: gamePage
        active: false
        anchors.fill: parent
        sourceComponent: GamePage { game: browse.game; motion: growth; stage: picture }
    }

    // Back goes to the tabs, and from there to Home.
    Keys.onEscapePressed: back()
    Keys.onBackPressed: back()
    function back() {
        if (tabs.activeFocus || App.mouse) {
            if (tab !== 0) choose(0, true);
            else if (page) page.toTop();
        } else {
            if (page) page.toTop();
            App.enter(tabs);
        }
    }
    Shortcut { sequences: ["Ctrl+F", "/"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(2, true) }
    Shortcut { sequences: ["Ctrl+,"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(3, true) }
    Shortcut { sequences: ["Ctrl+1"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(0, true) }
    Shortcut { sequences: ["Ctrl+2"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(1, true) }
    Shortcut { sequences: ["F5", "Ctrl+R"]; enabled: Nav.scope === browse && !App.player.active; onActivated: App.model.load() }
}
