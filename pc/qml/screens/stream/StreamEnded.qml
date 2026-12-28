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
    property bool join: false // nothing to play with yet, not even the free plan
    property int steps: 0
    function read() {
        failed = App.player.failed;
        elsewhere = App.player.takenOver;
        message = App.player.message;
        safe = failed && !elsewhere && App.player.offersSafeMode;
        // The game is still on, but it is the other device's to end.
        held = failed && !elsewhere && App.player.holdsSession;
        join = App.player.needsMembership;
    }
    Component.onCompleted: {
        read();
        Nav.push(page);
        swell.open = true;
        alert.enter();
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
    Alert {
        id: alert
        anchors.centerIn: parent
        opacity: swell.shown
        scale: swell.grow
        behind: page.behind
        above: App.player.game.valid ? App.player.game.title : ""
        title: page.elsewhere ? "Playing on another device" : page.join ? "No membership yet" : page.failed ? "The stream stopped" : "Session ended"
        message: page.elsewhere ? "Playing here takes it back from there." : page.message
        choices: {
            const out = [];
            if (page.join) out.push({ what: "join", text: "Join GeForce NOW" });
            if (page.failed) out.push({ what: "again", text: page.elsewhere ? "Play Here" : "Try Again" });
            if (page.safe) out.push({ what: "safe", text: "Try 1080p at 60 fps" });
            if (page.held) out.push({ what: "end", text: "End Game", danger: true });
            out.push({ what: "close", text: page.failed ? "Close" : "Done" });
            return out;
        }
        first: page.join ? "join" : page.failed && !page.elsewhere ? "again" : "close"
        onChosen: what => {
            const p = App.player;
            if (what === "join") App.model.openMemberships(); else if (what === "again") p.retry(); else if (what === "safe") p.retrySafe(); else if (what === "end") p.quit(); else p.dismiss();
        }
    }
}
