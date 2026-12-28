import QtQuick
import Kumori

// Asks before something that can't be taken back. Focus starts on Cancel, so a reflex does no harm.
FocusScope {
    id: dialog
    property string question
    property string about
    property string yes
    property var behind: own    // what its glass looks through
    signal agreed()
    signal closed()
    property bool done: false

    Component.onCompleted: { Nav.push(dialog); swell.open = true; alert.enter(); }
    Component.onDestruction: Nav.pop(dialog)
    // Decided, one way or the other. What is pressed while it leaves no longer counts.
    function leave() { done = true; swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; onGone: dialog.closed() }
    Behind { id: own; page: dialog.behind === own ? Nav.page : null }
    Shield { onOutside: dialog.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: (dialog.behind.clear ? 0.42 : 0.6) * swell.shown }
    Alert {
        id: alert
        anchors.centerIn: parent
        opacity: swell.shown
        scale: swell.grow
        behind: dialog.behind
        title: dialog.question
        message: dialog.about
        choices: [{ what: "yes", text: dialog.yes, danger: true }, { what: "cancel", text: "Cancel" }]
        first: "cancel"
        onChosen: what => {
            if (dialog.done) return;
            dialog.leave();
            if (what === "yes") dialog.agreed(); // which may take the dialog with it
        }
    }
}
