import QtQuick
import Kumori

// The surfaces that the groups of a page lie on, while one page takes the place of another. They stay
// in sight all the way: each goes from where it lay in the one to where it lies in the other, its two
// ends on springs of their own. What the new page has more of comes out of the last one, as one sheet
// that is drawn out and parts, and what it has less of goes back in there.
Item {
    id: folds
    property Item page: null // whose they are
    property real slow: 1
    readonly property var lies: page && page.carried ? page.parts.faces : null
    onLiesChanged: if (lies) aim()

    component End: Spring { near: 0.05 }
    readonly property list<Spring> tops: [End {}, End {}, End {}, End {}, End {}, End {}, End {}, End {}]
    readonly property list<Spring> bottoms: [End {}, End {}, End {}, End {}, End {}, End {}, End {}, End {}]
    Spring { id: dx; to: 0; response: 0.36 * folds.slow; damping: 0.9; near: 0.05 }
    Spring { id: dy; to: 0; response: 0.36 * folds.slow; damping: 0.9; near: 0.05 }
    Spring { id: fresh; to: 0; response: 0.5 * folds.slow; damping: 1; near: 0.002; onValueChanged: folds.draw() }
    readonly property point drift: Qt.point(dx.value, dy.value)
    readonly property real melt: fresh.value
    readonly property bool moving: fresh.moving // the last to come to rest
    // As the shader reads them: eight tops, then eight bottoms, in the window. Once a frame and not by a
    // binding, which each of the springs would set off again, and without lists, which leave so much behind
    // that clearing it away took a frame in every twenty.
    property matrix4x4 faces
    property var ends: null
    function draw() {
        if (!ends) ends = Array.from(tops).concat(Array.from(bottoms));
        const e = ends, at = page ? page.at : 0;
        faces = Qt.matrix4x4(e[0].value - at, e[1].value - at, e[2].value - at, e[3].value - at,
                             e[4].value - at, e[5].value - at, e[6].value - at, e[7].value - at,
                             e[8].value - at, e[9].value - at, e[10].value - at, e[11].value - at,
                             e[12].value - at, e[13].value - at, e[14].value - at, e[15].value - at);
    }

    // One that a page does not have lies on its last.
    function face(faces, i) { return faces[Math.min(i, faces.length - 1)] ?? [0, 0]; }
    function aim() {
        for (let i = 0; i < 8; i++) {
            const [top, bottom] = face(lies, i);
            tops[i].response = slow * (0.29 + 0.012 * i); tops[i].damping = 0.92;
            bottoms[i].response = slow * (0.33 + 0.014 * i); bottoms[i].damping = 0.84;
            tops[i].to = top;
            bottoms[i].to = bottom;
        }
    }
    function lie(faces, open) {
        for (let i = 0; i < 8; i++) {
            const [top, bottom] = face(faces, i);
            tops[i].snap(top);
            bottoms[i].snap(top + (bottom - top) * open);
        }
    }
    // They go under another page, or unfold under this one, with a push the way it goes.
    function go(next, x, y) {
        if (App.reduced) return;
        next.carried = true;
        if (next === page || !page) lie(next.parts.faces, 0.5);
        else {
            const by = next.at - page.at;
            if (!moving) { page.carried = true; lie(page.parts.faces, 1); }
            for (const list of [tops, bottoms]) for (const s of list) { const v = s.speed; s.snap(s.value + by); s.push(v); }
        }
        page = next;
        fresh.snap(1); fresh.to = 0;
        dx.push(-x * 9); dy.push(-y * 9);
        aim();
        draw();
    }
}
