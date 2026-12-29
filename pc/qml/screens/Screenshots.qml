import QtQuick
import Kumori

// One screenshot, filling the window. Left and right step through the others.
FocusScope {
    id: viewer
    property var urls: []
    property int index: 0
    signal closed()
    property bool leaving: false
    readonly property real shown: come.value

    Component.onCompleted: { Nav.push(viewer); stand.forceActiveFocus(); come.to = 1; }
    Component.onDestruction: Nav.pop(viewer)
    function leave() { if (leaving) return; leaving = true; come.to = 0; }
    function step(by) { const i = index + by; if (i >= 0 && i < urls.length) index = i; }
    // The catalogue's server resizes on request; the cards ask for 1280 wide.
    function full(u) { return u.replace("w=1280", "w=3840"); }

    Spring {
        id: come
        response: App.reduced ? 0.09 : 0.42
        damping: 1
        onMovingChanged: if (!moving && viewer.leaving) viewer.closed()
    }

    Shield { onOutside: viewer.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: viewer.shown }
    Item {
        id: stand
        anchors.fill: parent
        focus: true
        activeFocusOnTab: true
        Keys.onPressed: e => {
            if (e.key === Qt.Key_Left) viewer.step(-1);
            else if (e.key === Qt.Key_Right) viewer.step(1);
            else if (e.key === Qt.Key_Escape || e.key === Qt.Key_Back || e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) viewer.leave();
            else if (e.key !== Qt.Key_Up && e.key !== Qt.Key_Down) return;
            e.accepted = true;
        }
        Accessible.role: Accessible.Graphic
        Accessible.name: "Screenshot " + (viewer.index + 1) + " of " + viewer.urls.length
        opacity: viewer.shown
        scale: App.reduced ? 1 : 1.06 - 0.06 * viewer.shown
        // The card's picture is there at once, and the large one covers it.
        Art { anchors.centerIn: parent; width: Math.min(parent.width, parent.height * 16 / 9); height: width * 9 / 16; source: viewer.urls[viewer.index]; drawn: 1280 / Theme.density }
        Art { anchors.centerIn: parent; width: Math.min(parent.width, parent.height * 16 / 9); height: width * 9 / 16; source: viewer.full(viewer.urls[viewer.index]); visible: !failed }
    }
    TapHandler { acceptedButtons: Qt.BackButton; onTapped: viewer.leave() }

    component Arrow: Press {
        id: arrow
        property string icon
        property bool can: true
        width: 72; height: 112
        anchors.verticalCenter: parent.verticalCenter
        activeFocusOnTab: false
        followsPointer: false
        visible: App.mouse && can && viewer.shown > 0.5
        Rectangle { anchors.fill: parent; radius: Math.min(width, height) / 2; color: arrow.hovered ? "#fafafa" : "#99161616"; Behavior on color { ColorAnimation { duration: 110 } } }
        Icon { anchors.centerIn: parent; name: arrow.icon; size: 34; color: arrow.hovered ? Theme.ink : Theme.primary }
    }
    Arrow { x: 32; icon: "caret-left"; label: "Previous"; can: viewer.index > 0; onClicked: viewer.step(-1) }
    Arrow { x: parent.width - width - 32; icon: "caret-right"; label: "Next"; can: viewer.index < viewer.urls.length - 1; onClicked: viewer.step(1) }
}
