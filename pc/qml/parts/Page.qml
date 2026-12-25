import QtQuick
import Kumori

// A page that scrolls. The wheel, a touchpad, the arrows and a controller's stick all move the
// same spring, so changing hands halfway never jumps.
Item {
    id: page

    property bool current: true
    property real contentHeight: column.y + column.height + bottomSpace
    property real topSpace: 0
    property real bottomSpace: Theme.safeY
    property real spacing: 0
    property real headroom: 150 // kept clear at the top for the tab bar when focus moves
    readonly property real most: Math.max(0, contentHeight - height)
    readonly property alias at: scroll.value
    readonly property alias to: scroll.to
    readonly property bool moving: scroll.moving
    default property alias content: column.data
    property alias column: column

    readonly property bool carrying: current && moving
    onCarryingChanged: Nav.scrolling = carrying
    Component.onDestruction: if (carrying) Nav.scrolling = false
    onMostChanged: if (scroll.to > most) scroll.to = most

    function scrollTo(y, response) {
        scroll.response = App.reduced ? 0.09 : (response || 0.46);
        scroll.to = Math.max(0, Math.min(most, y));
    }
    function jump(y) { scroll.snap(Math.max(0, Math.min(most, y))); }
    // Brings something fully on screen, with room around it.
    function reveal(item, above, below) {
        const y = item.mapToItem(column, 0, 0).y + column.y;
        const top = y - (above || 0) - headroom;
        const bottom = y + item.height + (below || 0) + Theme.safeY - height;
        if (top < scroll.to) scrollTo(top);
        else if (bottom > scroll.to) scrollTo(Math.min(bottom, top));
    }

    Spring { id: scroll; response: 0.46; damping: 1; near: 0.05 }

    Column {
        id: column
        y: page.topSpace
        width: page.width
        spacing: page.spacing
        transform: Translate { y: -Math.round(scroll.value * Theme.density) / Theme.density }
    }

    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: e => {
            if (Math.abs(e.angleDelta.x) > Math.abs(e.angleDelta.y)) { e.accepted = false; return; }
            if (e.modifiers & Qt.ShiftModifier) { e.accepted = false; return; }
            // A touchpad says how far in pixels, and stays under the finger.
            if (e.pixelDelta.y !== 0) page.jump(scroll.value - e.pixelDelta.y / Theme.unit);
            else page.scrollTo(scroll.to - e.angleDelta.y / 120 * 190, 0.34);
        }
    }
    Connections {
        target: App
        enabled: page.current && page.visible
        function onScrolled(dy) { page.scrollTo(scroll.to + dy * 34, 0.3); }
    }

    // Shows where you are while it moves, and can be dragged.
    Item {
        id: bar
        visible: page.most > 1
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
        anchors.topMargin: 24
        anchors.bottomMargin: 24
        width: 36
        z: 50
        readonly property real grip: Math.max(80, height * page.height / Math.max(1, page.contentHeight))
        property bool wanted: page.moving && App.mouse || over.hovered || drag.active
        HoverHandler { id: over }
        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: 10
            width: over.hovered || drag.active ? 12 : 8
            radius: width / 2
            height: bar.grip
            y: (bar.height - bar.grip) * (page.most > 0 ? scroll.value / page.most : 0)
            color: drag.active ? "#b0ffffff" : "#66ffffff"
            opacity: bar.wanted ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: bar.wanted ? 90 : 500 } }
            Behavior on width { NumberAnimation { duration: 120 } }
        }
        DragHandler {
            id: drag
            target: null
            property real from
            onActiveChanged: if (active) from = scroll.value
            onTranslationChanged: if (active) page.jump(from + translation.y / (bar.height - bar.grip) * page.most)
        }
        TapHandler {
            onTapped: p => page.scrollTo((p.position.y - bar.grip / 2) / (bar.height - bar.grip) * page.most)
        }
    }
}
