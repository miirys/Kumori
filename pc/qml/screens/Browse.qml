import QtQuick
import QtQuick.Effects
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
        entrance.restart();
        if (byHand && page) page.first();
    }

    Connections {
        target: Nav
        function onGoTo(place) { if (place === "tabs") App.enter(tabs); else browse.choose(["home", "library", "search", "settings"].indexOf(place), true); }
        function onOpenGame(game, source) { browse.open(game, source); }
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
    Timer { id: release; interval: 60; onTriggered: if (!gamePage.active) Nav.held = "" }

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
            property real frost: 0
            opacity: 1 - frost
            layer.enabled: frost > 0.01 && App.rich && !App.reduced
            layer.effect: MultiEffect { blurEnabled: true; blurMax: 40; blur: content.frost; autoPaddingEnabled: false }
            NumberAnimation on frost { id: entrance; running: false; from: 1; to: 0; duration: App.reduced ? 90 : 420; easing.type: Easing.OutQuad }

            Repeater {
                id: pages
                model: ["Home", "Library", "Search", "SettingsPage"]
                Loader {
                    required property int index
                    required property string modelData
                    property bool seen: index === browse.tab
                    readonly property bool now: index === browse.tab
                    onNowChanged: if (now) seen = true
                    anchors.fill: parent
                    active: seen
                    visible: now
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
            property bool near: false
            property real last: 0
            property bool upward: true
            readonly property real at: browse.page && browse.page.at !== undefined ? browse.page.at : 0
            onAtChanged: { if (Math.abs(at - last) > 6) { upward = at < last; last = at; } }
            shown: at < 60 || upward && App.mouse || near || activeFocus
            onChosen: i => browse.choose(i, App.mouse)
            // Down lands on the category on show, never somewhere in its page.
            Keys.onDownPressed: e => { if (browse.settings && browse.page) browse.page.first(); else e.accepted = false; }
            Item {
                parent: under
                width: under.width
                height: 130
                HoverHandler { onHoveredChanged: tabs.near = hovered && App.mouse }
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
