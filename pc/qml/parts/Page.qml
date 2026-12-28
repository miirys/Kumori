import QtQuick
import Kumori

// A page that scrolls. The wheel, a touchpad, the arrows and a controller's stick all move the
// same spring, so changing hands halfway never jumps.
Item {
    id: page

    property bool current: true
    signal paged(real offset) // by the page keys or the right stick
    property real contentHeight: column.y + column.height + bottomSpace
    property real topSpace: 0
    property real bottomSpace: Theme.safeY
    property real spacing: 0
    property real barWidth: 36
    property real aside: 0 // how far outside its right edge the bar goes, for a page with rows all the way to it
    property real headroom: 150 // kept clear at the top for the tab bar when focus moves
    readonly property real most: Math.max(0, contentHeight - height)
    readonly property alias at: scroll.value
    // Only the column needs every pixel. Shelves look a little past either edge.
    readonly property real shelfAt: Math.floor(at / 64) * 64 - topSpace
    readonly property alias to: scroll.to
    readonly property bool moving: scroll.moving || wheel.active || drag.active
    default property alias content: column.data
    property alias column: column

    readonly property bool carrying: current && visible && enabled && moving
    // Over the last of a scroll a card may answer a pointer that comes to it.
    readonly property bool quick: drag.active || Math.abs(scroll.speed) > 140
    onCarryingChanged: { Nav.scrolling = carrying; App.watchScroll(carrying); }
    Component.onDestruction: if (carrying) Nav.scrolling = false
    onMostChanged: {
        if (scroll.value > most) jump(most);
        else if (scroll.to > most) scroll.to = most;
    }

    function scrollTo(y, response) {
        scroll.response = App.reduced ? 0.09 : (response || 0.46);
        scroll.to = whole(Math.max(0, Math.min(most, y)));
    }
    // It comes to rest on whole pixels, so that words are sharp there. On the way it lies between
    // them: moved by whole ones, the slow end of a scroll goes in steps.
    // Page Up and Page Down, from a keyboard. A controller's shoulder buttons are for the tabs.
    Keys.onPressed: e => {
        const way = e.key === Qt.Key_PageDown ? 1 : e.key === Qt.Key_PageUp ? -1 : 0;
        if (!way || App.pad) return;
        e.accepted = true;
        pageBy(way * height * 0.8);
    }
    function pageBy(distance, response) {
        const y = Math.max(0, Math.min(most, scroll.to + distance));
        paged(y);
        scrollTo(y, response);
    }
    function whole(y) { return Math.min(Math.round(y * Theme.density), Math.floor(most * Theme.density)) / Theme.density; }
    function halt() { jump(whole(scroll.value)); }
    function jump(y) { scroll.snap(Math.max(0, Math.min(most, y))); }
    // Brings something fully on screen, with room around it.
    function reveal(item, above, below) {
        const y = item.mapToItem(column, 0, 0).y + column.y;
        const top = y - (above || 0) - headroom;
        const bottom = y + item.height + (below || 0) + Theme.safeY - height;
        if (top < scroll.to) scrollTo(top);
        else if (bottom > scroll.to) scrollTo(Math.min(bottom, top));
    }

    // How far the page is ahead of where it was a moment ago, less than 0 on the way up. Unlike its
    // speed this never jumps, also under a finger, so what fades by it does not either.
    readonly property real haste: App.reduced ? 0 : Math.max(-0.36 * height, Math.min(0.36 * height, scroll.value - trail.value))
    Spring { id: trail; to: scroll.value; response: 0.28; damping: 1; near: 0.1 }

    Spring { id: scroll; response: 0.46; damping: 1; bounded: true; near: 0.2; onMovingChanged: if (!moving && !drag.active) drag.held = false }

    Column {
        id: column
        y: page.topSpace
        width: page.width
        spacing: page.spacing
        transform: Translate { y: -(page.moving ? scroll.value : Math.round(scroll.value * Theme.density) / Theme.density) }
    }

    WheelHandler {
        id: wheel
        enabled: page.current
        target: null
        activeTimeout: 0.06
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: e => {
            const pixels = e.pixelDelta.x !== 0 || e.pixelDelta.y !== 0;
            const delta = pixels ? e.pixelDelta : e.angleDelta;
            // Lifted off a touchpad, the page runs on.
            if (e.phase === Qt.ScrollEnd) { scroll.release(page.most, 1 / Theme.density); return; }
            if (Math.abs(delta.x) > Math.abs(delta.y) || e.modifiers & Qt.ShiftModifier) { e.accepted = false; return; }
            if (!delta.y) return;
            // A touchpad says how far in pixels, and stays under the finger.
            if (pixels) scroll.follow(-delta.y / Theme.unit, page.most);
            else drag.held = false, scroll.wheel(-delta.y / 120, 190, page.most, 1 / Theme.density);
        }
    }
    Connections {
        target: App
        enabled: page.current && page.visible && page.enabled
        function onScrolled(dy) {
            for (let i = page; i; i = i.parent) if (i === Nav.scope) { page.pageBy(dy * 34, 0.3); return; }
        }
    }

    // Shows where you are while it moves, and can be dragged.
    Item {
        id: bar
        visible: page.most > 1
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
        anchors.topMargin: 24
        anchors.bottomMargin: 24
        anchors.rightMargin: -page.aside
        width: page.barWidth
        z: 50
        readonly property real grip: Math.max(80, height * page.height / Math.max(1, page.contentHeight))
        property bool wanted: page.current && (page.moving && App.mouse || over.hovered || drag.active)
        HoverHandler { id: over }
        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: 10
            width: over.hovered || drag.active ? 12 : 8
            radius: width / 2
            height: bar.grip
            // It stays under the pointer, and the page glides after it.
            y: (bar.height - bar.grip) * (page.most > 0 ? (drag.held ? scroll.to : scroll.value) / page.most : 0)
            color: drag.active ? "#b0ffffff" : "#66ffffff"
            opacity: bar.wanted ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: bar.wanted || !page.current ? 90 : 500 } }
            Behavior on width { NumberAnimation { duration: 120 } }
        }
        DragHandler {
            id: drag
            target: null
            property real from
            property bool held: false // until the page has caught up
            onActiveChanged: if (active) { from = scroll.value; held = true; } else if (!scroll.moving) held = false
            // One pixel here is many on the page, so it goes there softly and not in steps.
            onTranslationChanged: if (active) page.scrollTo(from + translation.y / (bar.height - bar.grip) * page.most, 0.2)
        }
        TapHandler {
            onTapped: p => page.scrollTo((p.position.y - bar.grip / 2) / (bar.height - bar.grip) * page.most)
        }
    }
}
