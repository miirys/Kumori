import QtQuick
import Kumori

// Opens the lists of choices for a page or a row of buttons. One that is still going back into what
// it came from turns round when that is pressed again, and finishes by itself when another is.
Item {
    id: picks
    property bool several: true     // any number can be chosen, and the list stays for the next
    property Item page: Nav.page    // what the glass looks through
    property Item host: Nav.scopeRoot
    property real edge: -1          // of the panel they open beside, if there is one
    readonly property real spread: open.reduce((most, p) => Math.max(most, p.spread), 0)
    property var open: []
    function choose(row, options, read, write) {
        const now = open.find(p => p.row === row);
        if (now) { if (now.done) now.come(); else now.leave(); return; }
        if (open.some(p => !p.done)) return;
        open = open.concat(maker.createObject(host, { row: row, options: options, read: read, write: write }));
    }
    function leave() { for (const p of open) p.leave(); }
    Component.onDestruction: { for (const p of open) p.destroy(); }
    // Their buttons are about to move: one that is as good as back is done.
    function settle() { for (const p of open.slice()) if (p.back) p.closed(); }
    Component {
        id: maker
        Pick { id: one; several: picks.several; page: picks.page; edge: picks.edge; z: 90; onClosed: { picks.open = picks.open.filter(p => p !== one); destroy(); } }
    }
}
