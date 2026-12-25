import QtQuick
import Kumori

// How panels come and go: they swell in with a small settle and leave quickly and evenly.
Item {
    id: swell
    property bool open: false
    property real value: 0
    signal gone()
    onOpenChanged: {
        spring.stop();
        out.stop();
        if (open) { spring.from = value; spring.start(); }
        else out.start();
    }
    readonly property real shown: Math.max(0, Math.min(1, value))
    readonly property real grow: App.reduced ? 1 : 0.9 + 0.1 * value
    SpringRun { id: spring; onStepped: v => swell.value = v }
    NumberAnimation { id: out; target: swell; property: "value"; to: 0; duration: App.reduced ? 90 : 300; easing.type: Easing.InOutQuad; onFinished: swell.gone() }
}
