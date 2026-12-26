import QtQuick
import QtQuick.Effects
import Kumori

// Settings: categories on the left, the chosen one's page on the right. The page follows the
// arrows as they move along the categories.
Item {
    id: settings
    property bool current: false
    readonly property real at: 0
    readonly property var categories: [
        { id: "stream", title: "Stream", icon: "television", url: "SettingsStream.qml", group: "Streaming" },
        { id: "dlss", title: "DLSS", icon: "sparkle", url: "SettingsDlss.qml" },
        { id: "controllers", title: "Controllers", icon: "game-controller", url: "SettingsControllers.qml", group: "Input" },
        { id: "keyboard", title: "Mouse and Keyboard", icon: "keyboard", url: "SettingsKeyboard.qml" },
        { id: "account", title: "Account", icon: "user-circle", url: "SettingsAccount.qml", group: "General" },
        { id: "playtime", title: "Playtime", icon: "clock", url: "SettingsPlaytime.qml" },
        { id: "about", title: "About", icon: "info", url: "SettingsAbout.qml" },
        { id: "debug", title: "Debug", icon: "bug", url: "SettingsDebug.qml" }
    ]
    property int category: Math.max(0, categories.findIndex(c => c.id === App.startPage.split("/")[1]))
    property var slots: []           // the category's page, and those opened from it on top
    readonly property var front: slots.length ? slots[slots.length - 1] : null

    Component.onCompleted: put(categories[category].url, {}, Qt.vector4d(0, 22, 0.985, 18))
    function toTop() { if (front && front.page) front.page.scrollTo(0); }
    function first() { rows.itemAt(category).forceActiveFocus(Qt.OtherFocusReason); }

    function value(id) {
        const s = App.settings;
        switch (id) {
        case "stream": return Name.lines(s.lines) + " at " + s.fps + " fps";
        case "dlss": return s.dlssModel === "game" && s.dlssQuality === "game" && !s.dlssRays && s.dlssFrames === "game" ? "Game's choice" : "Custom";
        case "controllers": return App.pads.count === 0 ? "None connected" : App.pads.count === 1 ? App.pads.list[0].name : App.pads.count + " connected";
        case "keyboard": return App.shortcuts.standard ? "Standard shortcuts" : "Custom shortcuts";
        case "account": return App.model.userName;
        case "playtime": return App.model.unlimited ? "Unlimited" : App.model.timeLeft ? App.model.timeLeft + " left" : "";
        case "about": return "Version " + App.version;
        }
        return "";
    }

    function put(url, props, from) {
        const slot = slotMaker.createObject(pages);
        const p = Object.assign({ host: settings, current: true }, props);
        slot.load(url, p);
        slot.come(from);
        slots = slots.concat([slot]);
        return slot;
    }
    function show(i) {
        if (i === category && slots.length === 1) return;
        const down = i >= category;
        for (const s of slots) if (s.parked) s.destroy(); else s.go(Qt.vector4d(0, down ? -14 : 14, 1, 12), false);
        slots = [];
        category = i;
        put(categories[i].url, {}, Qt.vector4d(0, down ? 22 : -22, 0.985, 18));
    }
    function open(url, props) {
        if (!front || front.v < 0.3) return; // a second press while the page is still coming in
        const from = front;
        from.last = inPane() ? Window.window.activeFocusItem : null;
        const slot = put(url, Object.assign({ deeper: true }, props), Qt.vector4d(96, 0, 0.99, 14));
        from.go(Qt.vector4d(-72, 0, 0.98, 10), true);
        App.enter(slot);
    }
    function choose(title, options, read, write) { open("SettingsChoice.qml", { title: title, options: options, read: read, write: write }); }
    function back() {
        if (slots.length < 2) { first(); return; }
        const gone = front;
        slots = slots.slice(0, -1);
        gone.go(Qt.vector4d(72, 0, 0.98, 10), false);
        front.come(Qt.vector4d(-96, 0, 0.99, 14));
        if (front.last && front.last.visible) front.last.forceActiveFocus(Qt.OtherFocusReason);
        else App.enter(front);
    }
    function inPane() {
        for (let i = Window.window ? Window.window.activeFocusItem : null; i; i = i.parent) if (i === pane) return true;
        return false;
    }

    Component { id: slotMaker; PaneSlot {} }

    Column {
        id: rail
        // On a very wide window both stay together in the middle, so a row's value is near its name.
        x: Math.max(Theme.safeX, (Theme.w - 2000) / 2)
        y: 140
        width: 460
        spacing: 24
        Keys.onPressed: e => {
            if (e.key === Qt.Key_Right) { e.accepted = true; if (settings.front) App.enter(settings.front); }
            else if (e.key === Qt.Key_Up && !App.move(rail, Qt.Key_Up)) { e.accepted = true; Nav.goTo("tabs"); }
            else if (e.key === Qt.Key_Up) e.accepted = true;
            else if (e.key === Qt.Key_Down) { e.accepted = true; App.move(rail, Qt.Key_Down); }
            else if (e.key === Qt.Key_Left) e.accepted = true;
        }

        Glass {
            width: parent.width
            height: list.height + 48
            radius: 44
            // The selected category's fill glides from one to the next.
            Rectangle {
                id: fill
                readonly property Item row: rows.made > settings.category ? rows.itemAt(settings.category) : null
                x: 20
                y: list.y + glide.value
                width: parent.width - 40
                height: 68
                radius: 24
                color: "#1fffffff"
                Spring { id: glide; response: App.reduced ? 0.09 : 0.4; damping: 0.9; near: 0.05; to: fill.row ? fill.row.y + fill.row.above : 0; onToChanged: if (value === 0) snap(to) }
            }
            Column {
                id: list
                x: 20
                y: 28
                width: parent.width - 40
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
                        readonly property real above: about.group ? (index ? 56 : 40) : 6
                        width: list.width
                        height: above + 68
                        activeFocusOnTab: false
                        Words {
                            visible: !!spot.about.group
                            x: 22
                            y: spot.above - 40
                            text: spot.about.group ?? ""
                            size: Theme.caption
                            weight: Font.DemiBold
                            color: Theme.tertiary
                        }
                        RailRow {
                            focus: true
                            y: spot.above
                            width: parent.width
                            title: spot.about.title
                            icon: spot.about.icon
                            value: settings.value(spot.about.id)
                            selected: spot.index === settings.category
                            onPicked: settings.show(spot.index)
                            onClicked: { settings.show(spot.index); if (!App.mouse && settings.front) App.enter(settings.front); }
                        }
                    }
                }
            }
        }
        RailRow { x: 20; width: parent.width - 40; title: "Sign Out"; icon: "sign-out"; onClicked: asking.active = true }
    }

    Item {
        id: pane
        x: rail.x + rail.width + 40
        y: 140
        width: Theme.w - rail.x - x
        height: Theme.h - y - Theme.safeY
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
        Glass { anchors.fill: parent; radius: 44 }
        Item { id: pages; anchors.fill: parent; clip: true }
        TapHandler { acceptedButtons: Qt.BackButton; onTapped: if (settings.slots.length > 1) settings.back() }
    }

    Loader {
        id: asking
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: false
        z: 100
        sourceComponent: Confirm {
            icon: "sign-out"
            question: "Sign out of GeForce NOW?"
            about: "Games still running in the cloud keep running."
            yes: "Sign Out"
            onAgreed: App.model.signOut()
            onClosed: asking.active = false
        }
    }

    component RailRow: Press {
        id: row
        property string title
        property string icon
        property string value
        property bool selected: false
        signal picked()
        label: title + (value ? ", " + value : "")
        landing: selected
        height: 68
        followsPointer: false
        onActiveFocusChanged: if (activeFocus && !App.mouse) picked()
        z: lit ? 1 : 0
        scale: App.reduced ? 1 : 1 + 0.03 * lift.value
        Spring { id: lift; to: row.lit && !App.mouse ? 1 : 0; response: 0.44; damping: 0.84 }
        Rectangle { anchors.fill: parent; radius: 24; color: "#14ffffff"; opacity: row.hovered && App.mouse && !row.selected ? 1 : 0; Behavior on opacity { NumberAnimation { duration: 110 } } }
        Platter { id: platter; on: row.lit && !App.mouse; radius: 24 }
        Icon { x: 22; anchors.verticalCenter: parent.verticalCenter; name: row.icon; size: 34; color: Theme.mix(Theme.primary, Theme.ink, platter.amount) }
        Column {
            x: 82
            width: parent.width - x - 22
            anchors.verticalCenter: parent.verticalCenter
            Words { width: parent.width; text: row.title; size: 27; weight: Font.DemiBold; color: Theme.mix(Theme.primary, Theme.ink, platter.amount) }
            Words { visible: text !== ""; width: parent.width; text: row.value; size: 21; color: Theme.mix(Theme.tertiary, Theme.inkSecondary, platter.amount) }
        }
    }
}
