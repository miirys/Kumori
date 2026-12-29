import QtQuick
import Kumori

// A shelf's place on a page. The place is always there and always as tall, so the page keeps its
// length: a Column leaves out whatever is not visible. The shelf in it is made shortly before it
// scrolls into sight, a little at a time, and is drawn only while it is on screen.
Item {
    id: slot
    property real at: 0 // how far the page is scrolled
    property real goal: at // and where it is headed, when that is far off
    property bool placed: false
    property bool moving: false
    readonly property bool awaited: moving && seen && loader.status === Loader.Loading
    property alias sourceComponent: loader.sourceComponent
    property alias item: loader.item
    readonly property real onPage: y - at
    readonly property bool seen: placed && onPage < Theme.h + 128 && onPage + height > -64
    // Before the Column lays them out, every shelf appears to be the first one.
    // Keep a shelf a little longer on the way out in case the wheel turns back.
    // A hard flick goes past several screens in a moment, too fast to make any on the way.
    // While a game is played only what will be there when it ends is kept, with its pictures.
    readonly property bool near: Nav.resting ? seen : placed && (onPage < Theme.h * 4 && onPage + height > -Theme.h * 2 || bound > 0)
    readonly property bool far: Nav.resting ? !seen : bound <= 0 && (onPage > Theme.h * 4.5 || onPage + height < -Theme.h * 2.5)
    // A drag of the bar goes past rows by the dozen. Those where it ends are made on the way, with their
    // pictures: 1 for one of them, -1 for the others meanwhile.
    readonly property int bound: goal === at ? 0 : placed && y - goal < Theme.h && y - goal + height > 0 ? 1 : -1
    property bool warm: near
    property bool known: false // it has been seen before, also by a shelf made here earlier

    // How far over an edge of the window its pictures are, from 0 for all of them in sight to 1 for
    // none, and less than 0 at the top. A little past 1, since its title lies above them.
    readonly property real down: { let y = 0; for (let i = slot; i && loader.item && i !== loader.item.page.column; i = i.parent) y += i.y; return y; }
    readonly property real edge: {
        const s = loader.item, p = s ? s.page : null;
        if (!p) return 0;
        if (!seen) return onPage < 0 ? -1.3 : 1.3;
        const tall = Math.max(1, s.posterHeight), top = p.topSpace + down + s.headHeight, over = (p.at - top) / tall;
        if (over > 0) return -Math.min(1.3, over);
        // What the page opens with is there from the start, also where the window cuts it off.
        if (top + tall * 0.6 < p.height) return 0;
        return Math.max(0, Math.min(1.3, (top + tall - p.at - p.height) / tall));
    }
    // From the top of the window to its pictures, and from there to the foot. Away from both it does
    // not change, so that only the rows at an edge are drawn anew for it.
    readonly property point fold: {
        const s = loader.item, p = s ? s.page : null;
        if (!p || !seen) return Qt.point(120, 1e4);
        const y = p.topSpace + down + s.headHeight - p.at;
        return Qt.point(Math.min(120, y), Math.min(s.posterHeight + 84, p.height - y));
    }
    onNearChanged: if (near) warm = true
    onFarChanged: if (far) warm = false

    Connections {
        target: loader.item
        function onKnownChanged() { slot.known = true; }
    }
    Loader {
        id: loader
        active: slot.warm
        asynchronous: slot.moving || !slot.seen || !slot.visible // or on a page nobody is looking at
        visible: slot.seen || item && item.activeFocus
        onLoaded: { item.known = slot.known; item.edge = Qt.binding(() => slot.edge); item.fold = Qt.binding(() => slot.fold); }
    }
}
