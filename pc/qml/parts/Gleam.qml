import QtQuick
import Kumori

// The two lights in the edge of a tile or a button once it is up. They come in at two opposite corners
// and pass each other along the long sides, one over the top and one under the foot, to rest in the
// other two. Let go of, they go on a little that way while they fade. There is one Gleam per piece,
// and one that is not gone yet runs on from where it is.
QtObject {
    id: gleam
    property Press piece         // what it runs round
    property real radius: 0
    property bool lit: false
    property bool sudden: false  // its page is growing out of it
    property bool alone: false   // has nothing to do with the highlight
    readonly property real amount: much.value
    readonly property real head: follow.value // of the one above, in rounds, clockwise from the middle of the top
    // How fast it goes, up to 1, and less than 0 the other way round.
    readonly property real run: { const t = Math.min(1, Math.abs(follow.speed) / 0.2); return (follow.speed < 0 ? -1 : 1) * t * t * (3 - 2 * t); }

    signal came(real way) // the highlight, from the left (1) or the right (-1)

    property Spring much: Spring { to: gleam.lit && App.rich ? 1 : 0; response: App.reduced ? 0.09 : gleam.sudden ? 0.14 : 0.46; damping: 1; near: 0.002 }
    // One spring after another sets off as softly as it lands.
    property Spring lead: Spring { response: gleam.lit ? 1.1 : 0.7; damping: 1; near: 0.002 }
    property Spring follow: Spring { to: gleam.lead.value; response: gleam.lead.response; damping: 1; near: 0.002 }

    onLitChanged: {
        if (!piece || !App.rich || alone) return;
        if (lit) start();
        else {
            if (Nav.glint && Nav.glint.by === gleam) Nav.glint.until = Date.now();
            Qt.callLater(part); // by then it is known what has it next
        }
    }
    Component.onDestruction: if (Nav.glint && Nav.glint.by === gleam) Nav.glint = null

    function start() {
        const rest = around(Qt.point(-1e5, -1e5)), corner = around(Qt.point(1e5, -1e5));
        // From the one that had it a moment ago, or else from the pointer.
        const last = Nav.glint && Nav.glint.by !== gleam && Date.now() - Nav.glint.until < 500 ? Nav.glint : null;
        const from = last ? piece.mapFromItem(null, last.x, last.y) : App.mouse ? piece.pointer.position : null;
        const here = piece.mapToItem(null, piece.width / 2, piece.height / 2);
        Nav.glint = { by: gleam, x: here.x, y: here.y, until: Infinity };
        if (App.reduced) { put(rest); return; }
        const fresh = much.value < 0.03;
        if (fresh) put(rest + ((corner - rest) % 1 + 1) % 1);
        if (from) came(Math.max(-1, Math.min(1, (piece.width / 2 - from.x) / Math.max(1, piece.width / 2))));
        // The same place comes round every half, since there are two of them.
        lead.to = fresh ? rest : rest + Math.round((follow.value - rest) * 2) / 2;
    }
    // Where one that is always lit begins.
    readonly property real home: alone && piece && piece.width > 0 ? around(Qt.point(-1e5, -1e5)) : 0
    onHomeChanged: if (alone && !lead.moving && !follow.moving) put(home)
    // For one that is always lit: the two go on and change places.
    function swap(way) {
        if (!piece || !App.rich || App.reduced) return;
        const rest = around(Qt.point(-1e5, -1e5)), on = follow.value + 0.3 * follow.speed * lead.response;
        lead.to = rest + (Math.round((on - rest) * 2) + way) / 2;
    }
    function part() {
        if (!gleam || !gleam.around || lit || App.reduced || !piece) return; // its page may have gone meanwhile
        lead.to = follow.value - 0.05;
    }
    function put(at) { lead.snap(at); follow.snap(at); }

    // How far round the edge the nearest place to a point is; the shaders count the same way.
    function around(at) {
        const r = Math.min(radius, piece.width / 2, piece.height / 2), wide = piece.width / 2 - r, tall = piece.height / 2 - r;
        const x = at.x - piece.width / 2, y = at.y - piece.height / 2, bow = r * Math.PI / 2, quarter = wide + tall + bow;
        const dx = Math.abs(x) - wide, dy = Math.abs(y) - tall;
        const l = dx > 0 && dy > 0 ? wide + r * Math.atan2(dx, dy) : dx > dy ? quarter - Math.min(tall, Math.abs(y)) : Math.min(wide, Math.abs(x));
        return (x >= 0 ? (y < 0 ? l : 2 * quarter - l) : (y < 0 ? 4 * quarter - l : 2 * quarter + l)) / (4 * quarter);
    }
}
