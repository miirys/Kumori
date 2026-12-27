import QtQuick
import Kumori

// Where a page is while another takes its place. Its top and bottom are on springs of their own,
// like the two ends of the glass in the tab bar: the one in front leads and the rest comes after.
// Every new order is taken from where it is and as fast as it goes, so it can be turned round.
Item {
    id: carry
    property real deep: 0.045 // how much smaller it is when away
    property real soft: 11    // how blurred, in points
    readonly property vector3d first: Qt.vector3d(App.reduced ? 0 : ax.value, App.reduced ? 0 : ay.value, az.value)
    readonly property vector3d last: Qt.vector3d(App.reduced ? 0 : bx.value, App.reduced ? 0 : by.value, bz.value)
    readonly property bool moving: az.moving || bz.moving || ax.moving || bx.moving || ay.moving || by.moving
    readonly property bool shown: Math.min(az.value, bz.value) < 0.7 // as in turn.frag
    readonly property real here: 1 - Math.max(az.value, bz.value)

    Spring { id: ax; to: 0; damping: 0.84; near: 0.05 }
    Spring { id: bx; to: 0; damping: 0.84; near: 0.05 }
    Spring { id: ay; to: 0; damping: 0.84; near: 0.05 }
    Spring { id: by; to: 0; damping: 0.84; near: 0.05 }
    Spring { id: az; to: 0; damping: 1; near: 0.002 }
    Spring { id: bz; to: 0; damping: 1; near: 0.002 }

    function put(x, y, away) {
        ax.snap(x); bx.snap(x);
        ay.snap(y); by.snap(y);
        az.snap(away); bz.snap(away);
    }
    function run(x, y, away, lead, trail, fade) {
        ax.response = ay.response = lead;
        bx.response = by.response = trail;
        az.response = lead * fade;
        bz.response = trail * fade;
        ax.to = bx.to = x;
        ay.to = by.to = y;
        az.to = bz.to = away;
    }
    // From x, y unless it can still be seen. One that comes from above has its bottom in front.
    function arrive(x, y, quick, slow) {
        if (!shown && az.to !== 0) put(x, y, 1);
        run(0, 0, 0, y < 0 ? slow : quick, y < 0 ? quick : slow, 0.82);
    }
    function leave(x, y, quick) {
        // It answers in the very first frame.
        if (!moving) { ax.push(x * 6); bx.push(x * 6); ay.push(y * 6); by.push(y * 6); }
        run(x, y, 1, quick, quick * 1.1, 0.88);
    }
    // Steps back a little, for a page that is not there yet.
    function wait() { run(0, 0, 0.25, 0.3, 0.34, 1); }
    // In sight all along, and only a little behind what is around it.
    function trail(x, y) { put(x, y, 0); run(0, 0, 0, 0.42, 0.56, 1); }
    // Goes on from where another is.
    function follow(other) {
        const from = other.springs, mine = springs;
        for (let i = 0; i < mine.length; i++) { mine[i].snap(from[i].value); mine[i].push(from[i].speed); }
    }
    readonly property var springs: [ax, bx, ay, by, az, bz]
}
