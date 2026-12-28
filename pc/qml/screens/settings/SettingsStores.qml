import QtQuick
import Kumori

// The game stores the account is connected to, and those it could be.
PanePage {
    id: page
    title: "Game Stores"
    readonly property var stores: App.model.stores
    readonly property var on: stores.list.filter(s => s.connected)
    readonly property var off: stores.list.filter(s => !s.connected)
    readonly property bool busy: stores.list.some(s => s.doing !== "")
    Component.onCompleted: stores.read()

    function word(s) {
        return ({ opening: "Opening\u2026", browser: "Cancel", syncing: "Syncing\u2026", leaving: "Disconnecting\u2026" })[s.doing];
    }
    function press(s) {
        if (s.doing === "browser") { stores.cancel(); return; }
        if (busy) return;
        if (!s.connected) { stores.connectTo(s.code); return; }
        const can = [];
        if (s.syncs && !s.expired) can.push({ value: "sync", text: "Sync Now" });
        if (s.expired && s.links) can.push({ value: "connect", text: "Connect Again" });
        can.push({ value: "leave", text: "Disconnect" });
        host.choose(s.name, can, () => undefined, v => {
            if (v === "sync") stores.sync(s.code);
            else if (v === "connect") stores.connectTo(s.code);
            // Once the menu has given the keys back.
            else Qt.callLater(() => host.ask("Confirm.qml", { question: "Disconnect " + s.name + "?", about: "Games you own there leave your GeForce NOW library. They stay yours on " + s.name + "." + (s.links ? "" : " To connect it again you need the GeForce NOW app."), yes: "Disconnect" }, () => stores.leave(s.code)));
        });
    }

    Words {
        width: parent.width
        leftPadding: 28
        rightPadding: 28
        text: "Connect the stores you buy games from, and the games GeForce NOW can play appear in your library."
        color: Theme.secondary
        size: Theme.caption
        wrapMode: Text.WordWrap
        lineHeight: 1.15
    }
    Group {
        visible: page.stores.state === "reading" || page.stores.state === "unread"
        Entry { title: "Game Stores"; told: true; value: "Loading\u2026" }
    }
    Group {
        visible: page.stores.state === "failed"
        Entry { title: "Game Stores"; detail: "Can\u2019t reach NVIDIA"; value: "Try Again"; chevron: true; onClicked: page.stores.read() }
    }
    Group {
        visible: page.on.length > 0
        title: "Connected"
        Repeater { model: page.on.length; Store { store: page.on[index] ?? page.gone } }
    }
    Group {
        visible: page.off.length > 0
        title: page.on.length > 0 ? "Not Connected" : ""
        Repeater { model: page.off.length; Store { store: page.off[index] ?? page.gone } }
    }
    readonly property var gone: ({ code: "", name: "", connected: false, expired: false, about: "", doing: "", problem: "", syncs: false, links: false })

    component Store: Entry {
        required property int index
        property var store
        title: store.name
        detail: store.doing === "browser" ? "Finish signing in to " + store.name + " in your browser" : store.problem || store.about
        value: page.word(store) ?? (store.expired ? "Expired" : store.connected ? "" : store.links ? "Connect" : "Open GeForce NOW")
        picks: store.connected && store.doing === ""
        chevron: !store.connected && store.doing === ""
        enabled: !page.busy || store.doing !== ""
        onClicked: page.press(store)
    }
}
