import QtQuick
import Kumori

// Anything that can be pressed, with the mouse, a key or a controller. It takes focus from the
// pointer as it does from the arrows, so there is one highlight on screen, never two.
Item {
    id: press

    property string label
    property bool landing: false     // focus coming into its group lands here
    property bool followsPointer: true
    property alias hovered: hover.hovered
    property alias pointer: hover.point
    property bool keyed: false
    property bool marked: false      // the highlight of its list is on it
    readonly property bool pressed: tap.pressed || keyed
    readonly property bool lit: activeFocus && (!App.mouse || hover.hovered)

    signal clicked()

    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.focusable: true
    Accessible.focused: activeFocus
    Accessible.onPressAction: clicked()

    property real reach: 0           // how far around it still counts as pointing at it
    HoverHandler { id: hover; margin: press.reach }
    readonly property bool pointedAt: hover.hovered && App.mouse && App.pointing
    onPointedAtChanged: if (pointedAt && followsPointer) forceActiveFocus(Qt.MouseFocusReason)
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        // What is pressed has the focus, also when glass that was over it kept the pointer from it until now.
        onTapped: {
            if (press.followsPointer && !press.activeFocus) press.forceActiveFocus(Qt.MouseFocusReason);
            press.clicked();
        }
    }
    Keys.onPressed: e => {
        if (e.key !== Qt.Key_Return && e.key !== Qt.Key_Enter && e.key !== Qt.Key_Space && e.key !== Qt.Key_Select) return;
        e.accepted = true;
        if (e.isAutoRepeat) return;
        keyed = true;
        clicked();
    }
    Keys.onReleased: e => {
        if (e.key !== Qt.Key_Return && e.key !== Qt.Key_Enter && e.key !== Qt.Key_Space && e.key !== Qt.Key_Select) return;
        e.accepted = true;
        if (!e.isAutoRepeat) keyed = false; // a held key sends these too
    }
    onActiveFocusChanged: if (!activeFocus) keyed = false
}
