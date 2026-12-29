import QtQuick
import Kumori

// Opens the lists of choices for a row of buttons. One that is still going back into its button
// turns round when that is pressed again, and finishes by itself when another is.
Item {
    id: picks
    property var open: []
    function choose(row, options, read, write) {
        const now = open.find(p => p.row === row);
        if (now) { if (now.done) now.come(); else now.leave(); return; }
        if (open.some(p => !p.done)) return;
        open = open.concat(maker.createObject(Nav.scopeRoot, { row: row, options: options, read: read, write: write }));
    }
    Component.onDestruction: { for (const p of open) p.destroy(); }
    // Their buttons are about to move: one that is as good as back is done.
    function settle() { for (const p of open.slice()) if (p.back) p.closed(); }
    Component {
        id: maker
        DropPick { id: one; several: true; z: 90; onClosed: { picks.open = picks.open.filter(p => p !== one); destroy(); } }
    }
}
