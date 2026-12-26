import QtQuick
import Kumori

PanePage {
    id: page
    title: "Account"
    property string reload: "idle"
    function or(v) { return v ? v : "Unavailable"; }
    Group {
        title: "Profile"
        order: 1
        Entry { title: "Name"; value: page.or(App.model.userName); order: 1 }
        Entry { visible: App.model.email !== ""; title: "Email"; value: App.model.email; order: 2 }
    }
    Group {
        title: "Membership"
        order: 3
        Entry { title: "Plan"; value: page.or(App.model.tier); order: 3 }
        Entry { title: "Time Left This Month"; value: App.model.unlimited ? "Unlimited" : page.or(App.model.timeLeft); order: 4 }
        Entry { readonly property string best: { App.model.tier; return App.model.bestStream(); } visible: best !== ""; title: "Best Stream"; value: best; order: 5 }
    }
    Group {
        title: "Library"
        order: 6
        Entry { title: "Games"; value: App.model.library.count.toLocaleString(Qt.locale(), "f", 0); order: 6 }
        Entry {
            title: "Reload Library"
            icon: "arrow-clockwise"
            value: page.reload === "running" ? "Reloading\u2026" : page.reload === "done" ? "Up to date" : page.reload === "failed" ? "Couldn't reload" : ""
            order: 7
            onClicked: { if (page.reload === "running") return; page.reload = "running"; App.model.load(); if (!App.model.loading) page.reload = "done"; }
        }
    }
    Group {
        title: "Discord"
        order: 8
        Entry { title: "Show the Game You\u2019re Playing"; value: App.settings.discord ? "On" : "Off"; order: 8; onClicked: App.settings.discord = !App.settings.discord }
    }
    Connections {
        target: App.model
        function onLoadingChanged() {
            if (App.model.loading || page.reload !== "running") return;
            page.reload = App.model.problem ? "failed" : "done";
            calm.restart();
        }
    }
    Timer { id: calm; interval: 4000; onTriggered: page.reload = "idle" }
}
