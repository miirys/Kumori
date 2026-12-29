import QtQuick
import Kumori

// "End this game?" on a small pane. Focus starts on Cancel, so a reflex does no harm.
FocusScope {
    id: dialog
    property string game
    property var behind: own    // what its glass looks through
    signal agreed()
    signal closed()
    property bool done: false

    Component.onCompleted: { Nav.push(dialog); swell.open = true; pane.enter(); }
    Component.onDestruction: Nav.pop(dialog)
    // Decided, one way or the other. What is pressed while it leaves no longer counts.
    function leave() { done = true; swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; onGone: dialog.closed() }
    Behind { id: own; page: dialog.behind === own ? Nav.page : null }
    Shield { onOutside: dialog.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: (dialog.behind.clear ? 0.34 : 0.6) * swell.shown }
    Question {
        id: pane
        anchors.centerIn: parent
        value: swell.value
        behind: dialog.behind
        title: "End " + dialog.game + "?"
        message: "Unsaved progress will be lost."
        choices: [{ what: "no", text: "Cancel" }, { what: "yes", text: "End Game", danger: true }]
        first: "no"
        onChosen: what => {
            if (dialog.done) return;
            dialog.leave();
            if (what === "yes") dialog.agreed(); // which may take the dialog with it
        }
    }
}
