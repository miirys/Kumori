import QtQuick
import Kumori

// Settings: categories on the left, the chosen one's page on the right. The page follows the
// arrows as they move along the categories.
Item {
    id: settings
    property bool current: false
    readonly property real at: 0
    readonly property var categories: [
        { id: "stream", title: "Stream", icon: "monitor-play", url: "SettingsStream.qml" },
        { id: "sound", title: "Sound", icon: "speaker-high", url: "SettingsSound.qml" },
        { id: "playing", title: "While Playing", icon: "chart-bar", url: "SettingsPlaying.qml" },
        { id: "dlss", title: "DLSS", icon: "stack-simple", url: "SettingsDlss.qml" },
        { id: "controllers", title: "Controllers", icon: "game-controller", url: "SettingsControllers.qml", apart: true },
        { id: "keyboard", title: "Mouse and Keyboard", icon: "keyboard", url: "SettingsKeyboard.qml" },
        { id: "appearance", title: "Appearance", icon: "palette", url: "SettingsAppearance.qml", apart: true },
        { id: "playtime", title: "Playtime", icon: "timer", url: "SettingsPlaytime.qml" },
        { id: "stores", title: "Game Stores", icon: "storefront", url: "SettingsStores.qml" },
        { id: "about", title: "About", icon: "info", url: "SettingsAbout.qml" },
        { id: "account", title: "Account", icon: "user-circle", url: "SettingsAccount.qml", foot: true }
    ]
    property int category: Math.max(0, categories.findIndex(c => c.id === App.startPage.split("/")[1]))
    property var slots: []           // the category's page, and those opened from it on top
    readonly property var front: slots.length ? slots[slots.length - 1] : null

    Component.onCompleted: put(categories[category].url, {})
    function toTop() { if (front && front.page) front.page.scrollTo(0); }
    function first() { const row = rows.itemAt(category); if (row) row.forceActiveFocus(Qt.OtherFocusReason); }
    // The tab is being opened: the page unfolds a little behind the categories.
    function arrive(way) { if (front) front.come(48 * way, 0, -0.03); }

    function put(url, props) {
        const slot = slotMaker.createObject(pages, { folds: folds });
        const p = Object.assign({ host: settings, current: true }, props);
        slot.load(url, p);
        slots = slots.concat([slot]);
        return slot;
    }
    function show(i) {
        if (i === category && slots.length === 1) return;
        const way = i >= category ? 1 : -1, old = front;
        for (const s of slots) if (s !== old) s.destroy();
        slots = [];
        category = i;
        const next = put(categories[i].url, {});
        // Going through them quickly, each is a little ahead, so that there is always a name to read.
        next.come(0, 44 * way, old && old.coming && !old.readable ? 0.04 : 0);
        if (old) old.go(0, -30 * way, false);
    }
    function open(url, props) {
        if (!front || slots.length > 1 && !front.readable) return; // the second press of two
        const from = front;
        from.last = inPane() ? Window.window.activeFocusItem : null;
        const slot = put(url, Object.assign({ deeper: true }, props));
        slot.come(64, 0);
        from.go(-44, 0, true);
        App.enter(slot);
    }
    // A menu of choices, over the row that was pressed.
    function choose(title, options, read, write) {
        const row = Window.window.activeFocusItem;
        if (!row) return;
        if (menu.item && !menu.item.done) return;
        if (menu.item && menu.ask.row === row) { menu.item.come(); return; } // still on its way out
        menu.active = false;
        menu.ask = { row: row, options: options, read: read, write: write };
        menu.active = true;
    }
    function back() {
        if (slots.length < 2) { first(); return; }
        const gone = front;
        slots = slots.slice(0, -1);
        front.come(-44, 0, 0, front.last);
        gone.go(64, 0, false);
        if (front.last && front.last.visible) front.last.forceActiveFocus(Qt.OtherFocusReason);
        else App.enter(front);
    }
    function signOut() { asking.active = true; }
    // Something a page asks, over everything.
    function ask(url, about, then) { question.then = then; question.setSource(url, about ?? {}); }
    function inPane() {
        for (let i = Window.window ? Window.window.activeFocusItem : null; i; i = i.parent) if (i === pane) return true;
        return false;
    }

    Component { id: slotMaker; PaneSlot {} }
    // Drawn once, unseen, so that the first change of page does not wait for its shader.
    Cascade { parent: Nav.scopeRoot; width: 1; height: 1; source: Nav.ground; carry: Carry { Component.onCompleted: put(0, 0, 1) } leaving: true }

    Column {
        id: rail
        // On a very wide window both stay together in the middle, so a row's value is near its name.
        x: Math.max(Theme.safeX, (Theme.w - 1760) / 2)
        y: 140
        width: 420
        readonly property real each: Theme.h < 1160 ? 54 : 68
        // The hours and the account keep to the bottom, over who it is, and never come too near the rest.
        readonly property real free: Math.max(28, Theme.h - y - 44 - list.rest - time - 2 * each - 4 - 22 - who.height)
        readonly property real time: gone.visible ? gone.height + 20 : 0
        Keys.onPressed: e => {
            if (e.key === Qt.Key_Right) { e.accepted = true; if (settings.front) App.enter(settings.front); }
            else if (e.key === Qt.Key_Up && !App.move(rail, Qt.Key_Up)) { e.accepted = true; Nav.goTo("tabs"); }
            else if (e.key === Qt.Key_Up) e.accepted = true;
            else if (e.key === Qt.Key_Down) { e.accepted = true; App.move(rail, Qt.Key_Down); }
            else if (e.key === Qt.Key_Left) e.accepted = true;
        }

        Item {
            width: parent.width
            height: leaving.y + rail.each
            // One patch stays on the category that is open, a fainter one goes along with the pointer
            // and into the first where they meet.
            Glide { id: stays; seeks: false; target: rows.made > settings.category ? rows.itemAt(settings.category).line : null; inset: 0; radius: 18; strength: 0.09 }
            Glide { on: App.mouse || leaving.lit; other: stays.shape; inset: 0; radius: 18; strength: 0.06 }
            Column {
                id: list
                width: parent.width
                // Everything above the account.
                readonly property real rest: (settings.categories.length - 1) * (rail.each + 4) - 4 + settings.categories.filter(c => c.apart).length * 24
                Repeater {
                    id: rows
                    // Counts them as they come, which can be some time after `count` says they are there.
                    property int made: 0
                    onItemAdded: made++
                    model: settings.categories.length
                    FocusScope {
                        id: spot
                        required property int index
                        readonly property var about: settings.categories[index]
                        readonly property real above: about.foot ? rail.free + rail.time : about.apart ? 28 : index ? 4 : 0
                        readonly property alias line: name
                        width: list.width
                        height: above + rail.each
                        activeFocusOnTab: false
                        RailRow {
                            id: name
                            focus: true
                            y: spot.above
                            width: parent.width
                            title: spot.about.title
                            icon: spot.about.icon
                            selected: spot.index === settings.category
                            onPicked: settings.show(spot.index)
                            onClicked: { settings.show(spot.index); if (!App.mouse && settings.front) App.enter(settings.front); }
                        }
                    }
                }
            }
            RailRow {
                id: leaving
                y: who.y + who.height + 14
                width: parent.width
                title: "Sign Out"
                icon: "sign-out"
                danger: true
                onClicked: settings.signOut()
            }
            // In line with the icons and with where the rows end.
            Hours { id: gone; x: 22; y: list.rest + rail.free; width: parent.width - 44; run: settings.current }
            // Whose account it is.
            Item {
                id: who
                y: list.height + 14
                x: 22
                width: parent.width - 44
                height: 56
                Portrait { id: face; size: 56 }
                Column {
                    anchors { left: face.right; leftMargin: 16; right: parent.right; verticalCenter: face.verticalCenter }
                    spacing: 1
                    Words { width: parent.width; text: App.model.userName || "Your account"; size: 25; weight: Font.DemiBold; elide: Text.ElideRight }
                    Words { visible: text !== ""; width: parent.width; text: App.model.planLine; size: 20; color: Theme.tertiary; elide: Text.ElideRight }
                }
            }
        }
    }

    Item {
        id: pane
        x: Math.round((rail.x + rail.width + 64) * Theme.density) / Theme.density // or its layer is a little soft
        width: Math.min(1276, Theme.w - Theme.safeX - x)
        height: parent.height
        Keys.onPressed: e => {
            if (e.key === Qt.Key_Escape || e.key === Qt.Key_Back) {
                if (settings.slots.length < 2 && App.mouse) return;
                e.accepted = true;
                settings.back();
            } else if (e.key === Qt.Key_Left) {
                e.accepted = true;
                if (!App.move(settings.front, Qt.Key_Left)) settings.first();
            } else if (e.key === Qt.Key_Up) {
                e.accepted = true;
                if (!App.move(settings.front, Qt.Key_Up)) { settings.toTop(); Nav.goTo("tabs"); }
            } else if (e.key === Qt.Key_Down || e.key === Qt.Key_Right) {
                e.accepted = true;
                if (!App.move(settings.front, e.key) && e.key === Qt.Key_Down && settings.front.page) settings.front.page.scrollTo(settings.front.page.most);
            }
        }
        Folds { id: folds }
        Item { id: pages; anchors.fill: parent }
        TapHandler { acceptedButtons: Qt.BackButton; onTapped: if (settings.slots.length > 1) settings.back() }
    }

    Loader {
        id: menu
        property var ask: null
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: false
        z: 90
        sourceComponent: Pick { row: menu.ask.row; options: menu.ask.options; read: menu.ask.read; write: menu.ask.write; onClosed: menu.active = false }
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

    Loader {
        id: question
        parent: Nav.scopeRoot
        anchors.fill: parent
        z: 100
        property var then
        Connections {
            target: question.item
            ignoreUnknownSignals: true
            function onAgreed() { question.then?.(); }
            function onClosed() { question.source = ""; }
        }
    }

    component RailRow: Press {
        id: row
        property string title
        property string icon
        property bool selected: false
        property bool danger: false // red once you are on it, and not before
        signal picked()
        label: title
        landing: selected
        height: rail.each
        followsPointer: false
        readonly property bool glides: true
        scale: App.reduced ? 1 : 1 - 0.02 * push.value
        Spring { id: push; to: row.pressed && App.mouse ? 1 : 0; response: 0.22; damping: 0.8 }
        onActiveFocusChanged: if (activeFocus && !App.mouse) picked()
        Spring { id: chosen; to: row.selected || row.marked ? 1 : 0; response: App.reduced ? 0.09 : 0.3; damping: 1 }
        readonly property color ink: Theme.mix(Theme.secondary, danger ? Theme.danger : Theme.primary, chosen.value)
        Icon { x: 22; anchors.verticalCenter: parent.verticalCenter; name: row.icon; size: 30; color: row.ink }
        Words { x: 72; width: parent.width - x - 16; anchors.verticalCenter: parent.verticalCenter; text: row.title; size: 27; weight: Font.DemiBold; color: row.ink }
    }
}
