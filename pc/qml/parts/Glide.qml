import QtQuick
import Kumori

// The one highlight of a list. It glides from row to row under the pointer or the keys, the edge in
// front a little ahead of the one behind, and lies over the rows, which it only makes lighter. To a
// row that something else lies before, such as a heading or the gap between two groups, it does not
// cross over: it goes out where it was and comes up there.
Item {
    id: glide
    property Item target: null      // the row it belongs on
    property bool on: target !== null
    property real radius: 16
    property real inset: 6
    property real strength: 0.085
    // Where the row is. Reading each step on the way up keeps this true as rows come and go.
    readonly property rect spot: {
        if (!target) return Qt.rect(0, 0, 0, 0);
        let x = 0, y = 0;
        for (let i = target; i && i !== glide.parent; i = i.parent) { x += i.x; y += i.y; }
        return Qt.rect(x + inset, y + inset, target.width - inset * 2, target.height - inset * 2);
    }
    property Item last: null
    readonly property bool away: !on && amount.value < 0.02
    onSpotChanged: place()
    function place() {
        if (!target || spot.width <= 0 || last === target && top.to === spot.y && bottom.to === spot.y + spot.height && right.to === spot.x + spot.width) return;
        // Out of nowhere it is simply there, and so it is when the row it rests on moves.
        const over = last !== null && !away && last !== target && !joined(last, target);
        if (over) {
            const from = mark;
            ghost.x = from.x; ghost.y = from.y; ghost.width = from.width; ghost.height = from.height;
            leaving.snap(mark.opacity); leaving.to = 0;
            coming.snap(0); coming.to = 1;
        }
        if (over || last === null || away || last === target && !top.moving && !bottom.moving || App.reduced) {
            top.snap(spot.y); bottom.snap(spot.y + spot.height); left.snap(spot.x); right.snap(spot.x + spot.width);
        } else {
            const down = spot.y > top.to;
            top.response = down ? 0.27 : 0.17;
            bottom.response = down ? 0.17 : 0.27;
            top.to = spot.y; bottom.to = spot.y + spot.height; left.to = spot.x; right.to = spot.x + spot.width;
        }
        last = target;
    }
    onAwayChanged: if (away) last = null
    // Nothing but rows from the one to the other. Lists that do not say what their rows are have only rows.
    function joined(a, b) {
        if (a.glides !== true || b.glides !== true) return true;
        if (a.parent !== b.parent) return false;
        const from = Math.min(a.y, b.y), to = Math.max(a.y, b.y);
        for (const c of a.parent.children)
            if (c.visible && c.height > 0 && c.y > from && c.y < to && c.glides !== true) return false;
        return true;
    }

    Spring { id: top; damping: 0.92; near: 0.05 }
    Spring { id: bottom; damping: 0.92; near: 0.05 }
    Spring { id: left; response: 0.24; damping: 1; near: 0.05 }
    Spring { id: right; response: 0.24; damping: 1; near: 0.05 }
    // From one row to the next the pointer is over neither for a moment.
    property bool held: false
    onOnChanged: if (on) { linger.stop(); held = true; } else linger.restart()
    Component.onCompleted: held = on
    Timer { id: linger; interval: 90; onTriggered: glide.held = false }
    Spring { id: amount; to: glide.held ? 1 : 0; response: App.reduced ? 0.09 : glide.held ? 0.16 : 0.3; damping: 1 }

    Spring { id: leaving; to: 0; response: App.reduced ? 0.09 : 0.24; damping: 1 }
    Spring { id: coming; to: 1; response: App.reduced ? 0.09 : 0.18; damping: 1 }

    Rectangle {
        id: ghost
        radius: Math.min(glide.radius, height / 2)
        color: Qt.rgba(1, 1, 1, glide.strength)
        opacity: leaving.value
        visible: opacity > 0.004
    }
    Rectangle {
        id: mark
        // Far to go, it is drawn out only so much.
        readonly property real most: glide.spot.height * 1.45
        readonly property real tall: Math.max(0, bottom.value - top.value)
        x: left.value
        y: tall > most ? (bottom.to > bottom.value ? bottom.value - most : top.value) : top.value
        width: Math.max(0, right.value - left.value)
        height: Math.min(most, tall)
        radius: Math.min(glide.radius, height / 2)
        color: Qt.rgba(1, 1, 1, glide.strength)
        opacity: amount.value * coming.value
        visible: opacity > 0.004
    }
}
