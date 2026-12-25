import QtQuick
import QtQuick.Effects
import Kumori

// Carries one page into the Settings pane and out of it again. It can be turned round halfway.
Item {
    id: slot
    property alias page: loader.item
    property bool leaving: false
    property bool parked: false      // under a page opened from it, waiting
    property bool dropped: false     // gone for good once it is out
    property vector4d far: Qt.vector4d(0, 0, 1, 0) // x, y, scale, blur when away
    readonly property real v: how.value
    readonly property real c: Math.max(0, Math.min(1, v))
    property Item last: null

    anchors.fill: parent ?? undefined
    enabled: !leaving
    visible: !leaving || c > 0.004
    opacity: leaving ? c : Math.max(0.02, c)
    layer.enabled: App.rich && !App.reduced && c < 0.98 && far.w > 0
    layer.textureSize: Theme.pixels(width, height)
    layer.effect: MultiEffect { blurEnabled: true; blurMax: 24; blur: (1 - slot.c) * slot.far.w / 24; autoPaddingEnabled: false }
    transform: [
        Scale { origin.x: slot.width / 2; xScale: App.reduced ? 1 : 1 + (slot.far.z - 1) * (1 - slot.v); yScale: xScale },
        Translate { x: App.reduced ? 0 : slot.far.x * (1 - slot.v); y: App.reduced ? 0 : slot.far.y * (1 - slot.v) }
    ]
    Spring { id: how; to: 0; damping: 1; onValueChanged: if (slot.leaving && value < 0.004) Qt.callLater(slot.out) }
    Loader { id: loader; anchors.fill: parent }

    function out() { if (leaving && dropped) destroy(); }
    function load(url, props) { loader.setSource(url, props); }
    function come(from) {
        leaving = parked = false;
        far = from;
        how.response = App.reduced ? 0.09 : 0.6;
        how.to = 1;
        if (page) page.current = true;
    }
    function go(to, keep) {
        if (page) page.current = false;
        leaving = true;
        parked = keep;
        dropped = !keep;
        far = to;
        how.response = App.reduced ? 0.09 : 0.4;
        how.to = 0;
        if (how.value < 0.004) Qt.callLater(out);
    }
}
