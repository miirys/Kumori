import QtQuick
import Kumori

// The two lights in the edge of a tile or a button once it is up. They come in at two opposite corners
// and pass each other along the long sides, one over the top and one under the foot, to rest in the
// other two. Let go of, they go on a little that way while they fade. There is one Gleam per piece,
// and one that is not gone yet runs on from where it is.
//
// A button is `varied`: what its light does tells what happened, and mostly that is little. Only for what
// a page is for, come to at leisure, does it go all the way. Any other gets one short glint on the side the
// highlight came from. Passed over quickly, or come back to, a button is no more than lit.
QtObject {
    id: gleam
    property Press piece         // what it runs round
    property real radius: 0
    property bool lit: false
    property bool sudden: false  // its page is growing out of it
    property bool alone: false   // has nothing to do with the highlight
    property bool varied: false
    property bool main: false    // what its page is for
    property bool steady: false  // takes something away, so its light holds still
    property bool chosen: false  // in use already: both lights, where they rest
    property bool pressed: false // which gathers the light all round
    property string kind         // "run", "glint" or "calm", for as long as it is lit
    property real left: 0        // when it was last let go of
    readonly property real level: !varied ? 1 : pressed ? steady ? 0.7 : 1
        : kind === "run" ? lead.moving ? 1 : 0.5 : kind === "glint" ? lead.moving ? steady ? 0.5 : 0.9 : chosen ? 0.4 : 0.22 : 0.22
    readonly property real amount: much.value
    readonly property real lone: single.value // how much of the second light is out
    readonly property real head: follow.value // of the one above, in rounds, clockwise from the middle of the top
    // How fast it goes, up to 1, and less than 0 the other way round.
    readonly property real run: { const t = Math.min(1, Math.abs(follow.speed) / 0.2); return (follow.speed < 0 ? -1 : 1) * t * t * (3 - 2 * t); }

    signal came(real way) // the highlight, from the left (1) or the right (-1)

    property Spring much: Spring { to: gleam.lit && App.rich ? gleam.level : 0; response: App.reduced ? 0.09 : gleam.sudden ? 0.14 : gleam.pressed ? 0.16 : gleam.varied && to > 0 && value < to ? 0.26 : 0.46; damping: 1; near: 0.002 }
    // One spring after another sets off as softly as it lands.
    property Spring single: Spring { to: gleam.varied && gleam.kind !== "run" && !gleam.chosen && !gleam.pressed ? 1 : 0; response: 0.24; damping: 1; near: 0.002 }
    property Spring lead: Spring { response: gleam.kind === "glint" ? 0.42 : gleam.lit ? 1.1 : 0.7; damping: 1; near: 0.002 }
    property Spring follow: Spring { to: gleam.lead.value; response: gleam.lead.response; damping: 1; near: 0.002 }

    onLitChanged: {
        if (!piece || !App.rich || alone) return;
        if (lit) start();
        else {
            left = Date.now();
            if (Nav.glint && Nav.glint.by === gleam) Nav.glint.until = left;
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
        const now = Date.now(), passing = !!last && now - last.since < 300;
        Nav.glint = { by: gleam, x: here.x, y: here.y, since: now, until: Infinity };
        if (varied) kind = passing || now - left < 4000 ? "calm" : main && !steady ? "run" : "glint";
        if (App.reduced) { kind = "calm"; put(rest); return; }
        if (varied && kind !== "run") {
            const side = chosen ? rest : around(from ?? Qt.point(-1e5, -1e5));
            if (much.value < 0.03) { single.snap(single.to); put(side); }
            if (kind === "calm") { lead.to = follow.value; return; }
            // A short way along the edge, over the top or up from below as the highlight went.
            const over = steady || chosen ? 0.004 : 0.045, by = from && from.x > piece.width / 2 ? -over : over;
            if (much.value < 0.03) put(side - by);
            const way = side - follow.value;
            lead.to = follow.value + way - Math.round(way) + by;
            if (from && !steady) came(0.5 * Math.max(-1, Math.min(1, (piece.width / 2 - from.x) / Math.max(1, piece.width / 2))));
            return;
        }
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
