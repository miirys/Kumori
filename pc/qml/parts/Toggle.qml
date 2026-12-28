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
    Spring { id: at; to: toggle.on ? 1 : 0; onToChanged: if (!toggle.ready) snap(to); response: App.reduced ? 0.09 : 0.26; damping: 0.9 }
    Spring { id: push; to: toggle.held && !App.reduced ? 1 : 0; response: toggle.held ? 0.12 : 0.28; damping: 1 }
    // Halfway the knob and the track are the same grey, so the knob is through that in an instant.
    readonly property real turned: { const k = Math.max(0, Math.min(1, (at.value - 0.3) / 0.4)); return k * k * (3 - 2 * k); }
    property bool ready: false
    Component.onCompleted: { at.snap(on ? 1 : 0); ready = true; }
    Rectangle {
        x: 4 + (parent.width - width - 8) * at.value
        anchors.verticalCenter: parent.verticalCenter
        width: 34
        height: 34
        radius: 17
        scale: 1 - 0.07 * push.value
        color: Theme.mix(Qt.rgba(1, 1, 1, 0.92), Qt.rgba(0.1, 0.1, 0.1, 1), toggle.turned)
    }
}
