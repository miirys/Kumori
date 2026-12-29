import QtQuick
import Kumori

// How panels come and go: they swell in with a small settle and leave quickly and evenly.
//
// The first picture of a panel takes far longer than the ones after it: its shaders, its letters and
// its copies of the page are all made for it. One that `waits` has that behind it before it moves. It
// is there for a few frames, too faint to see, and its way in begins once those are on screen.
Item {
    id: swell
    property bool open: false
    property real value: 0
    property bool waits: false
    signal gone()
    onOpenChanged: {
        spring.stop();
        out.stop();
        making.running = open && waits;
        if (!open) out.start();
        else if (!waits) begin();
    }
    function begin() { waits = false; spring.from = value; spring.start(); }
    // Less than a step of a colour, and yet drawn. It differs from one frame to the next, so that each is.
    readonly property real shown: making.running ? 0.0012 + 0.0002 * (making.currentFrame % 2) : Math.max(0, Math.min(1, value))
    readonly property real grow: App.reduced ? 1 : 0.9 + 0.1 * value
    SpringRun { id: spring; onStepped: v => swell.value = v }
    FrameAnimation { id: making; onTriggered: if (currentFrame >= 3) { stop(); swell.begin(); } }
    NumberAnimation { id: out; target: swell; property: "value"; to: 0; duration: App.reduced ? 90 : 300; easing.type: Easing.InOutQuad; onFinished: swell.gone() }
}
