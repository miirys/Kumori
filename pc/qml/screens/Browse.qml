import QtQuick
import QtQuick.Effects
import Kumori

// Everything there is when signed in: the four tabs, what is behind them, and an open game's page.
Item {
    id: browse
    property int tab: ["home", "library", "search", "settings"].indexOf(App.startPage.split("/")[0]) > 0 ? ["home", "library", "search", "settings"].indexOf(App.startPage.split("/")[0]) : 0
    property int up: tab             // the page in place, which stays until the chosen one is made
    property int hand: 0             // focus goes along: 1 into the page, 2 from the tabs
    property bool landed: false
    property bool hurry: false
    property var game: null
    readonly property Item page: pages.made > tab && pages.itemAt(tab) ? pages.itemAt(tab).item : null
    readonly property bool settings: tab === 3
    property string part: ""         // of Settings, to open it at

    Component.onCompleted: { up = tab; landed = true; Nav.motion = growth; Nav.push(browse); if (page) page.first(); openFromStart(); }
    Component.onDestruction: { Nav.pop(browse); Nav.motion = null; }

    function openFromStart() {
        const parts = App.startPage.split("/");
        if (parts[0] === "game") Nav.openGame(App.model.hero, "");
    }

    function choose(i, byHand, fromTabs, at) {
        part = at || "";
        if (i === tab) {
            if (part && page) { toPart(); page.first(); }
            else if (byHand && page) page.toTop();
            return;
        }
        hand = byHand ? fromTabs ? 2 : 1 : 0;
        hurry = false;
        tab = i;
        Nav.column = -1;
        tabs.upward = true;
        turn();
    }
    // Every page is carried by itself, so a third tab, or the way back, just gives new orders to
    // those still on their way.
    function turn() {
        const next = pages.itemAt(tab), old = pages.itemAt(up);
        if (up === tab) next.carry.arrive(0, 0, 0.3, 0.36);
        else if (next.status !== Loader.Ready) { old.carry.wait(); late.restart(); return; }
        else {
            if (part) toPart();
            const way = tab > up ? 1 : -1;
            if (!next.carry.shown && next.item.arrive) next.item.arrive(way);
            old.carry.leave(-72 * way, 0, 0.34);
            next.carry.arrive(132 * way, 0, 0.36, 0.5);
            up = tab;
        }
        late.stop();
        // Focusing the search field or the first shelf would scroll it back into view.
        if (hand === 2 && page.at > 0) page.forceActiveFocus();
        else if (hand) page.first();
        hand = 0;
    }
    function toPart() {
        const all = page.categories, i = all.findIndex(c => c.id === part);
        part = "";
        if (i >= 0) page.show(i);
    }
    // Finishing one at once holds up everything, so it is only for one that takes far too long.
    Timer { id: late; interval: 900; onTriggered: browse.hurry = true }
    Timer { interval: 4; repeat: true; running: late.running; onTriggered: App.make(2) } // no more at a time than fits beside a frame

    Connections {
        target: Nav
        // "settings/stores" opens a page of Settings.
        function onGoTo(place) { const at = place.split("/"); if (place === "tabs") tabs.enter(); else browse.choose(["home", "library", "search", "settings"].indexOf(at[0]), true, false, at[1]); }
        function onOpenGame(game, source) { browse.open(game, source); }
    }

    // How many of the pages have been made or are being made ahead of time. It begins under the
    // opening, or whoever goes to another tab right after it is there before the page is.
    property int ahead: -1
    property int putOff: 0
    Timer {
        id: soon
        interval: Nav.opening ? 30 : 200
        running: !growth.artVisible && !App.player.active
        onTriggered: {
            if (growth.artVisible || App.player.active) return;
            // Something always moves while the player looks round, so it does not wait for long.
            if (Nav.scrolling || !Nav.opening && !App.atRest() && ++browse.putOff < 3) { restart(); return; }
            browse.putOff = 0;
            while (browse.ahead < pages.count - 1) {
                browse.ahead++;
                const next = pages.itemAt(browse.ahead);
                if (!next || next.status !== Loader.Ready) return; // there may be no place for it yet
            }
        }
    }

    // ---- A game's page ----

    GameMotion { id: growth; direct: App.mouse; onGone: browse.closed() }
    function open(g, source) {
        if (!g || !g.valid) return;
        if (growth.artVisible) {
            // One still on its way out makes room at once.
            if (!gamePage.item.leaving) return;
            closed();
        }
        Nav.held = source;
        Nav.backdrop = g;
        const from = source && source.indexOf("hero|") !== 0 ? Nav.tiles[source] ?? null : null;
        picture.card = from;
        picture.lent = from ? from.lend() : null;
        picture.tile = from ? from.drawn() : Qt.rect(0, 0, 0, 0);
        game = g;
        gamePage.asynchronous = false; // one still being made ahead is finished at once
        gamePage.active = true;
        gamePage.item.begin();
    }
    function closed() {
        const t = Nav.tiles[Nav.held];
        Nav.pop(gamePage.item, t);
        if (t && t.back) t.back();
        Nav.held = "";
    }
    // One page serves every game. It is made in small pieces while nothing moves, so that opening
    // the first game is not held up by it, and given up while a game is played.
    Timer {
        interval: 700
        repeat: true
        running: !growth.artVisible && gamePage.active === App.player.active && (App.player.active || browse.ahead >= pages.count - 1 && App.model.hero.valid)
        onTriggered: {
            if (App.player.active) { gamePage.active = false; browse.game = null; return; }
            if (!App.model.hero.valid || Nav.scrolling || !App.atRest()) return;
            browse.game = App.model.hero;
            gamePage.asynchronous = true;
            gamePage.active = true;
        }
    }

    // Rows out of sight are let go of as well, once the game's own page stands still over them. They
    // are made again a little at a time when the game is over.
    Timer { interval: 2000; running: App.player.active; onTriggered: Nav.resting = true }
    Connections { target: App.player; function onPhaseChanged() { if (!App.player.active) Nav.resting = false; } }

    Item {
        id: under
        anchors.fill: parent
        // Keep the tree in place. Changing visibility wakes every shelf on the first frame back.
        opacity: growth.covers ? 0 : 1
        focus: true

        // Everything the tab bar can hang over.
        Item {
            id: content
            anchors.fill: parent

            Item {
                id: ground
                anchors.fill: parent
                Ambient { id: ambient; anchors.fill: parent; visible: light.opacity < 1; covered: growth.artVisible || App.player.active || Nav.scrolling || Nav.opening }
                Rectangle {
                    id: light
                    anchors.fill: parent
                    color: "#080808"
                    opacity: dark.value
                    Spring { id: dark; to: browse.up === 3 ? 0.55 : 0; response: 0.5; damping: 1; near: 0.002 }
                }
            }
            Under {
                id: copy
                sourceItem: ground
                apart: 4 // there is nothing fine in it
                // Refresh the background before the tabs and banner need it again.
                live: !App.player.active && (!growth.artVisible || (growth.leaving && growth.grow < 0.65))
                Component.onCompleted: Nav.ground = copy
                Component.onDestruction: if (Nav.ground === copy) Nav.ground = null
            }

            // Drawn once, unseen, so that the first change of tab does not wait for its shader.
            Turn { width: 1; height: 1; source: copy; carry: Carry { Component.onCompleted: put(0, 0, 1) } }
            Ride { visible: Nav.opening; link: ({ blur: 1, opacity: 0.5, scaleX: 1, scaleY: 1, dy: 0 }); Words { text: "K" } } // and the first game's page not for this

            Repeater {
                id: pages
                property int made: 0 // its count is known before they are there
                onItemAdded: made++
                model: ["Home", "Library", "Search", "SettingsPage"]
                // The old one sinks back as the new one comes up, and only one's words show at a time.
                Loader {
                    id: place
                    required property int index
                    required property string modelData
                    property bool seen: index === browse.tab
                    readonly property bool now: index === browse.tab
                    onNowChanged: if (now) seen = true
                    readonly property Carry carry: Carry { parent: place; soft: place.modelData === "SettingsPage" ? 11 : 0 } // artwork stays sharp
                    Component.onCompleted: carry.put(0, 0, now ? 0 : 1)
                    enabled: now
                    layer.enabled: (carry.moving || carry.here < 0.99) && visible // also while it waits, drawn back
                    layer.live: now
                    layer.smooth: true
                    layer.mipmap: App.rich && !App.reduced && carry.soft > 0
                    layer.effect: Turn { carry: place.carry }
                    layer.textureSize: Theme.pixels(width, height)
                    anchors.fill: parent
                    // The other pages are made in small pieces once this one is up, so that going to
                    // one for the first time does not stop everything for a moment.
                    active: seen || index <= browse.ahead
                    asynchronous: browse.landed && !(now && browse.hurry)
                    onStatusChanged: if (status === Loader.Ready && index <= browse.ahead) soon.restart()
                    onLoaded: if (browse.landed && now && browse.up !== index) browse.turn()
                    // While it is made some of it is there already, which nobody should see.
                    visible: now && status === Loader.Ready || carry.shown
                    source: modelData + ".qml"
                    Binding { target: item; property: "current"; value: now && !growth.artVisible; when: item !== null }
                }
            }
        }

        // Up from the top of a page reaches the tabs; they step aside while the page is read.
        TabBar {
            id: tabs
            anchors.horizontalCenter: parent.horizontalCenter
            current: browse.tab
            ground: content
            z: 10
            readonly property bool near: edge.hovered && App.mouse
            property real last: 0
            property bool upward: true
            readonly property real at: browse.page && browse.page.at !== undefined ? browse.page.at : 0
            onAtChanged: { if (Math.abs(at - last) > 6) { upward = at < last; last = at; } }
            property bool wanted: false
            function enter() {
                if (visible) App.enter(tabs);
                else wanted = true;
            }
            onVisibleChanged: if (visible && wanted) {
                wanted = false;
                if (Nav.scope === browse) App.enter(tabs);
            }
            shown: wanted || at < 60 || upward && App.mouse || near || activeFocus || account.active || face.activeFocus && !App.mouse
            onChosen: i => browse.choose(i, App.mouse, true)
            // Down lands on the category on show, never somewhere in its page.
            Keys.onDownPressed: e => { if (browse.settings && browse.page) browse.page.first(); else e.accepted = false; }
            // The arrows choose as they go, so past the last tab it is always Settings that is open.
            Keys.onRightPressed: e => { if (browse.settings) face.call(); else e.accepted = false; }
            Keys.onUpPressed: face.call()
            // It lies over the bar, which would else take the pointer from it on its way past, go
            // back for want of it, and so on.
            Item {
                parent: under
                width: under.width
                height: tabs.height + 46
                z: 11
                HoverHandler { id: edge }
            }
        }

        // Whose account it is. It comes and goes with the tabs, and makes way for Settings.
        Press {
            id: face
            readonly property bool over: hovered && App.mouse
            readonly property bool on: !browse.settings || called || account.active
            property bool called: false // by the keys, from Settings
            readonly property real shine: 0.16 * Math.max(0, Math.min(1, rise.value))
            function call() { called = true; forceActiveFocus(Qt.OtherFocusReason); }
            function rest() { if (!activeFocus && !account.active) called = false; }
            function ask() {
                forceActiveFocus(Qt.OtherFocusReason); // which has it back when the panel closes
                if (account.item) account.item.come(); // still on its way out
                else account.active = true;
            }
            label: "Account"
            // From a page Up goes to the tabs, also where this is nearer.
            activeFocusOnTab: tabs.activeFocus || activeFocus
            followsPointer: false
            z: 10
            x: Theme.w - Theme.safeX - width
            y: tabs.y + (tabs.height - height) / 2
            width: tabs.tabHeight
            height: width
            visible: tabs.visible && (on || there.value > 0.01)
            enabled: on
            opacity: Math.max(0, Math.min(1, there.value))
            transform: Translate { x: App.reduced ? 0 : 40 * (1 - there.value) }
            scale: App.reduced ? 1 : 1 + 0.12 * rise.value - 0.06 * push.value
            onActiveFocusChanged: Qt.callLater(rest)
            onClicked: ask()
            Keys.onLeftPressed: App.enter(tabs)
            Keys.onRightPressed: {}
            Keys.onUpPressed: {}
            Keys.onDownPressed: if (browse.page) browse.page.first()
            Spring { id: there; to: face.on ? 1 : 0; response: App.reduced ? 0.09 : 0.36; damping: 1 }
            Spring { id: rise; to: face.over || face.lit ? 1 : 0; response: App.reduced ? 0.09 : 0.4; damping: 0.78 }
            Spring { id: push; to: face.pressed ? 1 : 0; response: 0.2; damping: 1 }
            HoverHandler { blocking: true } // nor is what lies under this one pointed at
            RectangularShadow { anchors.fill: parent; radius: width / 2; blur: 22; offset.y: 5; color: "#40000000" }
            Portrait { size: face.width; shine: face.shine; Accessible.ignored: true }
        }
    }
    Loader {
        id: account
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: false
        z: 90
        sourceComponent: AccountMenu {
            button: face
            onSettingsAsked: browse.choose(3, true, false, "account")
            onSignOutAsked: asking.active = true
            onClosed: { Qt.callLater(face.rest); account.active = false; } // which takes the panel with it, so last
        }
    }
    Loader {
        id: asking
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: false
        z: 100
        sourceComponent: Confirm {
            question: "Sign out of GeForce NOW?"
            about: "Games still running in the cloud keep running."
            yes: "Sign Out"
            onAgreed: App.model.signOut()
            onClosed: asking.active = false
        }
    }
    // Here and not in Settings, as the player may have gone on while a picture was being read.
    Loader {
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: Profile.editing && !App.player.active
        z: 100
        sourceComponent: PictureCrop { onClosed: Profile.leave() }
    }

    GameStage { id: picture; anchors.fill: parent; game: browse.game; motion: growth; visible: growth.artVisible && browse.game !== null || first }
    Loader {
        id: gamePage
        active: false
        visible: growth.artVisible
        anchors.fill: parent
        sourceComponent: GamePage { game: browse.game; motion: growth; stage: picture }
    }

    // Back goes to the tabs, and from there to Home.
    Keys.onEscapePressed: back()
    Keys.onBackPressed: back()
    // The shoulder buttons go to the tab beside this one from wherever the focus is.
    Keys.onPressed: e => shoulder(e)
    function shoulder(e) {
        const way = e.key === Qt.Key_PageDown ? 1 : e.key === Qt.Key_PageUp ? -1 : 0;
        if (!way || !App.pad || growth.artVisible) return;
        e.accepted = true;
        if (!e.isAutoRepeat && tab + way >= 0 && tab + way < pages.count) choose(tab + way, true, tabs.activeFocus || face.activeFocus);
    }
    function back() {
        if (tabs.activeFocus || App.mouse) {
            if (tab !== 0) choose(0, true);
            else if (page) page.toTop();
        } else {
            if (page) page.toTop();
            tabs.enter();
        }
    }
    Shortcut { sequences: ["Ctrl+F", "/"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(2, true) }
    Shortcut { sequences: ["Ctrl+,"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(3, true) }
    Shortcut { sequences: ["Ctrl+1"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(0, true) }
    Shortcut { sequences: ["Ctrl+2"]; enabled: Nav.scope === browse && !App.player.active; onActivated: browse.choose(1, true) }
    Shortcut { sequences: ["F5", "Ctrl+R"]; enabled: Nav.scope === browse && !App.player.active; onActivated: App.model.load() }
}
