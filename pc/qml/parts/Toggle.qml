import QtQuick
import Kumori

// On or off, as a switch.
Rectangle {
    id: toggle
    property bool on: false
    width: 70
    height: 42
    radius: 21
    color: Theme.mix(Qt.rgba(1, 1, 1, 0.16), Qt.rgba(1, 1, 1, 0.92), at.value)
    Spring { id: at; to: toggle.on ? 1 : 0; onToChanged: if (!toggle.ready) snap(to); response: App.reduced ? 0.09 : 0.3; damping: 0.86 }
    property bool ready: false
    Component.onCompleted: { at.snap(on ? 1 : 0); ready = true; }
    ShaderEffect {
        anchors.fill: parent
        fragmentShader: "qrc:/shaders/knob.frag.qsb"
        readonly property real radius: 17
        readonly property real along: 21 + (toggle.width - 42) * at.value
        readonly property real turned: Math.max(0, Math.min(1, at.value))
        readonly property size size: Qt.size(width, height)
    }
}
