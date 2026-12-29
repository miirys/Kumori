import QtQuick
import Kumori

// The end of a session, or a stream that stopped: which, why, and the useful next step first.
FocusScope {
    id: page
    // As they were when it ended: closing the page clears them while it still fades.
    readonly property alias behind: behind
    property bool failed: false
    property bool elsewhere: false
    property string message
    property bool safe: false
    property bool held: false
    property bool join: false
    property int steps: 0
    readonly property bool stopped: failed && !elsewhere && !join // it can be tried again, in more than one way
    function read() {
        failed = App.player.failed;
        elsewhere = App.player.takenOver;
        message = App.player.message;
        safe = failed && !elsewhere && App.player.offersSafeMode;
        // The game is still on, but it is the other device's to end.
        join = App.player.needsMembership;
        held = failed && !elsewhere && App.player.holdsSession;
    }
    property bool made: false
    Component.onCompleted: { made = true; come(); }
    // A new try can fail before the page has gone. The one for waiting had the keys by then, and is on its way out.
    onEnabledChanged: if (enabled && made && parent) come();
    function come() {
        read();
        Nav.push(page);
        swell.open = true;
        if (stopped) pane.enter(); else (join ? membership : close).forceActiveFocus(Qt.OtherFocusReason);
    }
    Component.onDestruction: Nav.pop(page)
    // The panel goes first, so its words never lie over the page's own. A new try can fail before it
    // has gone, for another reason.
    Connections { target: App.player; function onPhaseChanged() { if (App.player.phase === Player.None) swell.open = false; else if (App.player.phase === Player.Ended) page.read(); } }
    Keys.onEscapePressed: App.player.dismiss()
    Keys.onBackPressed: App.player.dismiss()

    Swell { id: swell }
    StreamBackdrop { id: art; anchors.fill: parent }
    Behind { id: behind; page: art }
    Question {
        id: pane
        visible: page.stopped
        anchors.centerIn: parent
        large: true
        value: swell.value
        behind: page.behind
        icon: "warning"
        above: App.player.game.valid ? App.player.game.title : ""
        title: "The stream stopped"
        message: page.message
        first: "again"
        choices: {
            const out = [];
            if (page.safe) out.push({ what: "safe", text: "Try in Safe Mode", lit: "1080p at 60 fps" });
            if (page.held) out.push({ what: "end", text: "End Game", danger: true });
            out.push({ what: "close", text: "Close" }, { what: "again", text: "Try Again" });
            return out;
        }
        onChosen: what => {
            const p = App.player;
            if (what === "again") p.retry(); else if (what === "safe") p.retrySafe(); else if (what === "end") p.quit(); else p.dismiss();
        }
    }
    Item {
        visible: !page.stopped
        anchors.centerIn: parent
        width: 1000
        height: words.height + 108
        opacity: swell.shown
        scale: swell.grow
        Sheet { anchors.fill: parent; behind: page.behind }
        Column {
            id: words
            y: 52
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 128
            Icon { name: page.elsewhere ? "monitor" : page.failed ? "warning" : "check"; size: 88; anchors.horizontalCenter: parent.horizontalCenter }
            Item { width: 1; height: 28 }
            Words { width: parent.width; text: App.player.game.valid ? App.player.game.title : ""; visible: text !== ""; size: Theme.callout - 1; weight: Font.DemiBold; color: Theme.secondary; horizontalAlignment: Text.AlignHCenter; bottomPadding: 8 }
            Words { width: parent.width; text: page.elsewhere ? "Playing on another device" : page.join ? "No membership yet" : page.failed ? "The stream stopped" : "Session ended"; size: Theme.title; weight: Font.Bold; horizontalAlignment: Text.AlignHCenter; Accessible.role: Accessible.Heading }
            Words { width: parent.width; topPadding: 14; text: page.elsewhere ? "Playing here takes it back from there." : page.message; color: Theme.secondary; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; lineHeight: 1.15 }
            Item { width: 1; height: 44 }
            Grid {
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property bool stacked: page.join || page.safe && page.held
                // As many as there are: it leaves a gap for a column with nothing in it, and is off centre then.
                columns: stacked ? 1 : Math.max(1, (page.failed ? 1 : 0) + (page.safe ? 1 : 0) + (page.held ? 1 : 0) + 1)
                spacing: stacked ? 16 : 20
                Action { id: membership; under: behind.clear; over: behind.frost; visible: page.join; text: "Join GeForce NOW"; minimum: 520; onClicked: App.model.openMemberships() }
                Action { id: again; under: behind.clear; over: behind.frost; visible: page.failed; text: page.elsewhere ? "Play Here" : "Try Again"; icon: page.elsewhere ? "play" : "arrow-clockwise"; minimum: parent.stacked ? 520 : 0; onClicked: App.player.retry() }
                Action { under: behind.clear; over: behind.frost; visible: page.safe; text: "Try in Safe Mode"; litText: "1080p at 60 fps"; minimum: parent.stacked ? 520 : 0; onClicked: App.player.retrySafe() }
                Action { under: behind.clear; over: behind.frost; visible: page.held; text: "End Game"; danger: true; minimum: parent.stacked ? 520 : 0; onClicked: App.player.quit() }
                Action { id: close; under: behind.clear; over: behind.frost; text: page.failed ? "Close" : "Done"; minimum: parent.stacked ? 520 : 200; onClicked: App.player.dismiss() }
            }
        }
    }
}
