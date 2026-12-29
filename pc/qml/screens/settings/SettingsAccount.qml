import QtQuick
import Kumori

PanePage {
    id: page
    title: "Account"
    property string reload: "idle"
    function or(v) { return v ? v : "Unavailable"; }
    function change() { if (Profile.chosen) Profile.edit(); else Profile.choose(Window.window); }
    Group {
        title: "Profile"
        Item {
            width: parent.width
            height: 144
            Press {
                id: picture
                x: 28
                anchors.verticalCenter: parent.verticalCenter
                width: 96
                height: 96
                label: Profile.chosen ? "Edit Picture" : "Choose Picture"
                activeFocusOnTab: false // the rows under it do the same
                followsPointer: false
                scale: App.reduced ? 1 : 1 + 0.05 * rise.value - 0.05 * push.value
                onClicked: page.change()
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                Spring { id: rise; to: picture.hovered && App.mouse ? 1 : 0; response: App.reduced ? 0.09 : 0.42; damping: 0.8 }
                Spring { id: push; to: picture.pressed ? 1 : 0; response: 0.22; damping: 1 }
                Portrait { size: picture.width; shine: 0.1 * Math.max(0, Math.min(1, rise.value)) }
            }
            Column {
                anchors { left: picture.right; leftMargin: 26; right: parent.right; rightMargin: 28; verticalCenter: parent.verticalCenter }
                spacing: 2
                Words { width: parent.width; text: App.model.userName || "Your account"; size: Theme.shelf }
                Words { visible: text !== ""; width: parent.width; text: App.model.planLine; size: Theme.caption; color: Theme.secondary }
            }
        }
        Entry { id: chooser; title: "Choose Picture"; icon: "upload-simple"; value: Profile.busy ? "Opening\u2026" : Profile.problem; onClicked: Profile.choose(Window.window) }
        Entry { visible: Profile.chosen; title: "Edit Picture"; icon: "frame-corners"; onClicked: Profile.edit() }
        Entry { visible: Profile.chosen; title: "Remove Picture"; icon: "x"; onClicked: { chooser.forceActiveFocus(Qt.OtherFocusReason); Profile.remove(); } }
        Entry { visible: App.model.email !== ""; title: "Email"; told: true; value: App.model.email }
    }
    Group {
        title: "Membership"
        Entry { visible: App.model.tier !== ""; title: "Plan"; told: true; value: App.model.tier }
        Entry { visible: App.model.plan === "none"; title: "Join GeForce NOW"; detail: "This account has no membership yet. The free plan is enough to play."; icon: "arrow-square-out"; onClicked: App.model.openMemberships() }
        Entry { visible: App.model.plan === "failed"; title: "Read Membership Again"; detail: "Until it is known, games start in 1080p at 60 fps"; icon: "arrow-clockwise"; onClicked: App.model.readMembership() }
        Entry { visible: App.model.plan === "known"; title: "Time Left This Month"; told: true; value: App.model.unlimited ? "Unlimited" : page.or(App.model.timeLeft) }
        Entry { readonly property string best: { App.model.tier; return App.model.bestStream(); } visible: best !== ""; title: "Best Stream"; told: true; value: best }
    }
    Group {
        title: "Library"
        Entry { title: "Games"; told: true; value: App.model.library.count.toLocaleString(Qt.locale(), "f", 0) }
        Entry {
            title: "Reload Library"
            icon: "arrow-clockwise"
            value: page.reload === "running" ? "Reloading\u2026" : page.reload === "done" ? "Up to date" : page.reload === "failed" ? "Couldn\u2019t reload" : ""
            onClicked: { if (page.reload === "running") return; page.reload = "running"; App.model.load(); if (!App.model.loading) page.reload = "done"; }
        }
    }
    Group {
        title: "Discord"
        Entry { detail: "Runs a helper named after the game while you play"; title: "Show the Game You\u2019re Playing"; toggles: true; on: App.settings.discord; onClicked: App.settings.discord = !App.settings.discord }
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
