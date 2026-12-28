import QtQuick
import Kumori

// The one highlight of a list. It lies over the rows, which it only makes lighter, and goes along
// with the pointer or the keys. In a gap or on a heading it stays with the nearest row, and from
// there it glides on to the next, so there is always one and never two. Its rows are all those
// beside it that say they `glides`.
Item {
    id: glide
    property bool on: true          // its list is in use
    property bool carried: false    // the list is being scrolled, and it along with its row
    property bool held: false       // the rows are changing: it lets go, and asks where they are once they rest
    property bool seeks: true       // else it is told its target
    property Item target: null      // the row it belongs on
    property Item other: null       // another mark, which it never adds to: where both lie, only that one shows
    property real radius: 16
    property real inset: 6
    property real strength: 0.085
    property real past: 48          // how far beyond its first and last row it still holds on
    readonly property alias shape: mark
    readonly property bool glides: false // and is no row itself

    // ---- Which row ----
    HoverHandler { id: over; parent: glide.parent; enabled: glide.seeks && glide.on; margin: 12; onPointChanged: if (glide.pointed) glide.seek() }
    readonly property bool pointed: over.hovered && App.mouse
    readonly property var places: pointed && !held ? gather(parent, 0, 0, Infinity, []) : []
    readonly property Item focused: seeks && on && !App.mouse ? Window.activeFocusItem : null
    onPlacesChanged: seek()
    onFocusedChanged: seek()
    onOnChanged: seek()
    onCarriedChanged: seek()
    // Every row inside `item` and where it is. What a fold hides of them does not count.
    function gather(item, x, y, end, out) {
        for (const c of item.children) {
            // Nothing else of what is no row is read here, or all this ran again each time a mark moved.
            if (c.glides === false || !c.visible || !c.enabled || c.marks === true) continue; // one that scrolls has its own
            const top = y + c.y, bottom = Math.min(end, top + c.height);
            if (c.glides === undefined) gather(c, x + c.x, top, c.clip ? bottom : end, out);
            else if (c.width > 0 && bottom > top) out.push({ row: c, x: x + c.x, y: top, right: x + c.x + c.width, bottom: bottom });
        }
        return out;
    }
    function holds(item) {
        if (!item || item.glides !== true) return false;
        for (let i = item.parent; i && i.marks !== true; i = i.parent) if (i === parent) return true;
        return false;
    }
    function seek() {
        if (!seeks) return;
        if (!App.mouse || !on || !pointed) { target = on && holds(focused) ? focused : null; return; }
        const x = Math.max(0, Math.min(parent.width - 1, over.point.position.x)), y = over.point.position.y;
        let best = null, least = Infinity, above = false, below = false;
        for (const r of places) {
            above = above || r.y <= y;
            below = below || r.bottom > y;
            if (carried && r.row !== target) continue;
            const off = Math.max(0, r.y - y, y - r.bottom + 1) + Math.max(0, r.x - x, x - r.right + 1);
            // Halfway between two it does not waver, but a row the pointer is on has it at once.
            const far = off <= 0 ? -1 : r.row === target ? Math.max(0, off - 8) : off;
            if (far < least) { least = far; best = r.row; }
        }
        // It lets go where there is nothing to choose for a while, and soon past either end.
        target = least <= (above && below ? 100 : past) ? best : null;
        // The keys go on from where it lies.
        if (target && target.followsPointer && !target.activeFocus && (least < 0 || holds(Window.activeFocusItem))) target.forceActiveFocus(Qt.MouseFocusReason);
    }

    // ---- Where it is ----
    // It belongs to its row and goes wherever that goes. What the springs carry is only how far it
    // still is from there, and how much larger.
    property Item row: null         // the last one it had, while it goes out
    readonly property rect home: {
        let x = 0, y = 0;
        for (let i = row; i && i !== glide.parent; i = i.parent) { x += i.x; y += i.y; }
        return row ? Qt.rect(x + inset, y + inset, row.width - inset * 2, row.height - inset * 2) : Qt.rect(0, 0, 0, 0);
    }
    property rect spot              // stays when its row is taken away
    onHomeChanged: if (row) spot = home
    onTargetChanged: {
        if (seeks && row) row.marked = false;
        if (!target) { linger.restart(); return; }
        linger.stop();
        if (seeks) target.marked = true;
        const was = Qt.rect(spot.x, spot.y, spot.width, spot.height), same = row === target;
        row = target;
        if (amount.value < 0.02 || App.reduced && !same) {
            for (const s of [aside, along, wide, tall]) s.snap(0);
            // From one list into another it is still the same one.
            const from = Nav.glide;
            amount.snap(pointed && !App.reduced && from && from !== glide && from.scope === Nav.scope ? from.hand(glide) : 0);
        } else if (!same) take(was);
        amount.to = 1;
        if (pointed) { Nav.glide = glide; scope = Nav.scope; }
    }
    property Item scope: null       // the layer it was seen on
    function hand(to) {
        if (amount.value < 0.1) return 0;
        const at = mapToItem(to, mark.x, mark.y), much = mark.opacity * strength / to.strength;
        to.take(Qt.rect(at.x, at.y, mark.width, mark.height));
        amount.snap(0);
        return Math.min(1, much);
    }
    // On from there, as fast as it goes.
    function take(at) {
        aside.shift(at.x - spot.x);
        along.shift(at.y + at.height / 2 - spot.y - spot.height / 2);
        wide.shift(at.width - spot.width);
        tall.shift(at.height - spot.height);
    }
    Spring { id: aside; to: 0; response: 0.18; damping: 1; bounded: true; near: 0.05 }
    Spring { id: along; to: 0; response: 0.18; damping: 1; bounded: true; near: 0.05 }
    Spring { id: wide; to: 0; response: 0.18; damping: 1; bounded: true; near: 0.05 }
    Spring { id: tall; to: 0; response: 0.18; damping: 1; bounded: true; near: 0.05 }
    // Its far end trails a little, the more the faster it goes, but never by much.
    readonly property real trail: {
        const by = Math.abs(along.speed) * 0.02, most = spot.height * 0.24;
        return by > 0 && !App.reduced ? by * most / (by + most) : 0;
    }
    // Out of the list and back in again within a moment, nothing happens.
    Timer { id: linger; interval: 160; onTriggered: amount.to = 0 }
    Spring { id: amount; to: 0; response: App.reduced ? 0.09 : to ? 0.16 : 0.3; damping: 1 }
    readonly property real met: {
        if (!other) return 0;
        const o = other;
        const across = Math.min(mark.x + mark.width, o.x + o.width) - Math.max(mark.x, o.x), down = Math.min(mark.y + mark.height, o.y + o.height) - Math.max(mark.y, o.y);
        return Math.max(0, across) * Math.max(0, down) / Math.max(1, mark.width * mark.height) * o.opacity;
    }

    Rectangle {
        id: mark
        x: glide.spot.x + aside.value
        y: glide.spot.y + along.value - tall.value / 2 - (along.speed > 0 ? glide.trail : 0)
        width: glide.spot.width + wide.value
        height: glide.spot.height + tall.value + glide.trail
        radius: Math.min(glide.radius, height / 2)
        color: Qt.rgba(1, 1, 1, glide.strength)
        opacity: amount.value * (1 - glide.met)
        visible: opacity > 0.004
    }
}
