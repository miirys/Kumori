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
    // Its blocks come in one after the other, from here.
    property bool coming: false
    property point from
    readonly property bool busy: coming || carry.moving
    readonly property bool readable: carry.here > 0.75 && (!coming || since.time > 0.26)
    Clock { id: since; end: App.reduced ? 0.15 : 1.35; onDone: slot.coming = false }
    property Item last: null
    readonly property real time: coming ? since.time : since.end
    // Room at both sides, so that nothing is cut off on the way. In whole pixels, for its layer.
    readonly property real room: Math.round(120 * Theme.density) / Theme.density

    x: -room
    width: parent ? Math.ceil((parent.width + 2 * room) * Theme.density) / Theme.density : 0
    height: parent ? parent.height : 0
    enabled: !leaving
    visible: !leaving || carry.shown
    layer.enabled: busy && visible
    layer.smooth: true
    layer.mipmap: App.rich && !App.reduced
    layer.textureSize: Theme.pixels(width, height)
    layer.effect: Cascade { carry: slot.carry; cuts: slot.page ? slot.page.cuts : []; time: slot.coming ? since.time : 1e3; from: slot.from }
    Carry { id: carry; deep: 0.025; soft: 9; onShownChanged: if (!shown) Qt.callLater(slot.out) }
    Loader { id: loader; x: slot.room; width: slot.parent ? slot.parent.width : 0; height: slot.height }

    function out() { if (leaving && dropped && !carry.shown) destroy(); }
    function load(url, props) { loader.setSource(url, props); }
    function come(x, y) {
        const back = parked || carry.moving;
        leaving = parked = false;
        if (back) carry.arrive(x, y, 0.32, 0.46);
        else begin(x, y, -0.05); // the one before makes room first
        if (page) page.current = true;
    }
    function begin(x, y, at) {
        from = App.reduced ? Qt.point(0, 0) : Qt.point(x, y);
        coming = true;
        since.start(at);
    }
    // Takes the place of one that was still coming in, and finishes its way.
    function relieve(other) {
        carry.follow(other.carry);
        carry.arrive(0, 0, 0.32, 0.46);
        begin(other.from.x, other.from.y, other.time);
        other.dropped = other.leaving = true;
        other.destroy();
    }
    function go(x, y, keep) {
        if (page) page.current = false;
        leaving = true;
        parked = keep;
        dropped = !keep;
        carry.leave(x, y, 0.24);
        if (!carry.shown) Qt.callLater(out);
    }
}
