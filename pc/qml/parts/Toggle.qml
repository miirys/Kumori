import QtQuick
import Kumori

// On or off, as a switch.
Rectangle {
    id: toggle
    property bool on: false
    property bool held: false // whatever it is part of is being pressed
    width: 70
    height: 42
    radius: 21
    color: Theme.mix(Qt.rgba(1, 1, 1, 0.16), Qt.rgba(1, 1, 1, 0.92), at.value)
    Spring { id: at; to: toggle.on ? 1 : 0; onToChanged: if (!toggle.ready) snap(to); response: App.reduced ? 0.09 : 0.32; damping: 0.92 }
    Spring { id: push; to: toggle.held && !App.reduced ? 1 : 0; response: toggle.held ? 0.14 : 0.32; damping: 1 }
    // Halfway the knob and the track are the same grey, so the knob is through that in a frame or two.
    readonly property real turned: { const k = Math.max(0, Math.min(1, (at.value - 0.35) / 0.3)); return k * k * (3 - 2 * k); }
    property bool ready: false
    Component.onCompleted: { at.snap(on ? 1 : 0); ready = true; }
    ShaderEffect {
        anchors.fill: parent
        fragmentShader: "qrc:/shaders/knob.frag.qsb"
        readonly property real radius: 17 * (1 - 0.07 * push.value)
        readonly property real along: 21 + (toggle.width - 42) * at.value
        readonly property real turned: toggle.turned
        readonly property size size: Qt.size(width, height)
    }
}
