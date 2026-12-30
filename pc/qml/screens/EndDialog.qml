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
    property bool agrees: false
    property Item asker: null   // the button that had the focus

    Component.onCompleted: { asker = Window.activeFocusItem; Nav.push(dialog); come(); }
    Component.onDestruction: Nav.pop(dialog)
    function come() { done = away = false; swell.open = true; pane.enter(); }
    // Decided, one way or the other. What is pressed while it leaves no longer counts, but for the button
    // that asked, which can be seen again by then: it asks once more.
    function leave() { done = true; swell.open = false; }
    readonly property bool again: done && !agrees && !!asker && asker.visible && asker.enabled
    property bool away: false   // left with Escape, so that the next key is meant for that button
    function goBack() { if (!done) away = true; leave(); }
    Keys.onEscapePressed: goBack()
    Keys.onBackPressed: goBack()

    Swell { id: swell; onGone: dialog.closed() }
    Behind { id: own; page: dialog.behind === own ? Nav.page : null }
    Shield { onOutside: if (dialog.again && dialog.asker.contains(mapToItem(dialog.asker, mouseX, mouseY))) dialog.come(); else dialog.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: (dialog.behind.clear ? 0.34 : 0.6) * swell.shown }
    Question {
        id: pane
        anchors.centerIn: parent
        value: swell.value
        behind: dialog.behind
        title: "End " + dialog.game + "?"
        message: "Unsaved progress will be lost."
        choices: [{ what: "no", text: "Cancel" }, { what: "yes", text: "End Game", danger: true, quiet: true }]
        first: "no"
        onChosen: what => {
            if (dialog.done) { if (dialog.again && dialog.away) dialog.come(); return; }
            dialog.agrees = what === "yes";
            dialog.leave();
            if (dialog.agrees) dialog.agreed(); // which may take the dialog with it
        }
    }
}
