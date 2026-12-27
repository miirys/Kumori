import QtQuick
import Kumori

// Carries one page into the Settings pane and out of it again. It can be turned round halfway.
Item {
    id: slot
    property alias page: loader.item
    property alias carry: carry
    property bool leaving: false
    property bool parked: false      // under a page opened from it, waiting
    property bool dropped: false     // gone for good once it is out
    property Folds folds
    // Its rows come in one after the other, from here and beginning with this one.
    property bool coming: false
    property point from
    property int lead: 0
    readonly property bool busy: coming || carry.moving || !leaving && folds.moving && !App.reduced
    onBusyChanged: if (page) page.carried = busy
    readonly property bool readable: carry.here > 0.75 && (!coming || since.time > 0.24)
    Clock { id: since; end: App.reduced ? 0.1 : 0.9; onDone: slot.coming = false }
    property Item last: null
    readonly property real time: coming ? since.time : since.end
    // Room at both sides, so that nothing is cut off on the way. In whole pixels, for its layer.
    readonly property real room: Math.round(120 * Theme.density) / Theme.density

    x: -room
    width: parent ? Math.ceil((parent.width + 2 * room) * Theme.density) / Theme.density : 0
    height: parent ? parent.height : 0
    z: leaving ? -1 : 0
    visible: !leaving || carry.shown
    layer.enabled: busy && visible
    layer.smooth: true
    layer.mipmap: App.rich && !App.reduced
    layer.textureSize: Theme.pixels(width, height)
    layer.effect: Cascade {
        carry: slot.carry; folds: slot.folds; leaving: slot.leaving; room: slot.room
        parts: slot.page?.parts ?? { ends: [], faces: [] }; at: slot.page?.at ?? 0
        time: slot.coming ? since.time : 1e3; from: slot.from; lead: slot.lead
    }
    Carry { id: carry; deep: 0.025; soft: 9; onShownChanged: if (!shown) Qt.callLater(slot.out) }
    Loader {
        id: loader
        x: slot.room
        width: slot.parent ? slot.parent.width : 0
        height: slot.height
        onLoaded: if (!slot.folds.page) slot.folds.page = item // the very first one, which can take its time
    }
    // Not by being disabled, which would dim its rows at once.
    Shield { anchors.fill: loader; visible: slot.leaving }

    function out() { if (leaving && dropped && !carry.shown) destroy(); }
    function load(url, props) { loader.setSource(url, props); }
    function come(x, y, at, row) {
        const seen = leaving && carry.shown; // turned round before it was gone
        leaving = parked = false;
        page.current = true;
        folds.go(page, x, y);
        if (seen) carry.arrive(x, y, 0.3, 0.38);
        else {
            carry.put(0, 0, 0);
            from = App.reduced ? Qt.point(0, 0) : Qt.point(x, y);
            lead = page.rowAt(row);
            since.start(at || 0);
            coming = true;
        }
    }
    function go(x, y, keep) {
        page.current = false;
        leaving = true;
        parked = keep;
        dropped = !keep;
        carry.leave(x, y, App.reduced ? 0.12 : coming ? 0.18 : 0.26); // half there, it goes sooner
        if (!carry.shown) Qt.callLater(out);
    }
}
