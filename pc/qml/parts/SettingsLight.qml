import QtQuick
import Kumori

// Behind Settings: silk drifting on black. Drawn small, thirty times a second, and scaled up,
// which something this soft cannot be told from full size.
Item {
    id: light
    property bool shown: false
    property bool covered: false
    property real glow: 0
    property real ground: 0
    visible: glow > 0 || ground > 0

    states: State { name: "on"; when: light.shown; PropertyChanges { light.glow: 1; light.ground: 1 } }
    // The ground comes up a moment after the light and goes first, so one dissolves into the
    // other instead of the screen dipping to black between them.
    transitions: [
        Transition {
            to: "on"
            NumberAnimation { property: "glow"; duration: App.reduced ? 90 : 900; easing.type: Easing.InOutQuad }
            SequentialAnimation {
                PauseAnimation { duration: App.reduced ? 0 : 200 }
                NumberAnimation { property: "ground"; duration: App.reduced ? 90 : 900; easing.type: Easing.InOutQuad }
            }
        },
        Transition {
            from: "on"
            NumberAnimation { property: "ground"; duration: App.reduced ? 90 : 700; easing.type: Easing.InOutQuad }
            SequentialAnimation {
                PauseAnimation { duration: App.reduced ? 0 : 150 }
                NumberAnimation { property: "glow"; duration: App.reduced ? 90 : 900; easing.type: Easing.InOutQuad }
            }
        }
    ]

    Rectangle { anchors.fill: parent; color: "black"; opacity: light.ground }
    ShaderEffect {
        id: silk
        width: 640
        height: 360
        blending: false
        property real time: 30
        readonly property real aspect: Theme.w / Theme.h
        property vector4d lightsA: Qt.vector4d(0, 0, 0, 0)
        property vector4d lightsB: Qt.vector4d(0, 0, 0, 0)
        fragmentShader: "qrc:/shaders/light.frag.qsb"
        layer.enabled: true
        layer.smooth: true
        layer.textureSize: Qt.size(640, 360)
        visible: false

        function fract(x) { return x - Math.floor(x); }
        function hash(x, y) {
            let px = fract(x * 123.34), py = fract(y * 456.21);
            const d = px * (px + 45.32) + py * (py + 45.32);
            px += d; py += d;
            return fract(px * py);
        }
        function noise(x, y) {
            const ix = Math.floor(x), iy = Math.floor(y), fx = x - ix, fy = y - iy;
            const ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
            const top = hash(ix, iy) * (1 - ux) + hash(ix + 1, iy) * ux;
            const bottom = hash(ix, iy + 1) * (1 - ux) + hash(ix + 1, iy + 1) * ux;
            return top + (bottom - top) * uy;
        }
        function ease(x) { const t = Math.max(0, Math.min(1, (x - 0.25) / 0.5)); return t * t * (3 - 2 * t) * 1.3 - 0.15; }
        function path(t, k) {
            return [ease(noise(t * 0.031 + k * 13.7, k * 7.1) * 0.6 + noise(t * 0.083 + k * 3.3, k * 1.9 + 5) * 0.4),
                    ease(noise(k * 4.3 + 2, t * 0.027 + k * 11.1) * 0.6 + noise(k * 9.7, t * 0.071 + k * 2.3 + 8) * 0.4)];
        }
        function place() {
            const a = path(time, 0), b = path(time, 1), c = path(time, 2), d = path(time, 3);
            lightsA = Qt.vector4d(a[0], a[1], b[0], b[1]);
            lightsB = Qt.vector4d(c[0], c[1], d[0], d[1]);
        }
        Component.onCompleted: place()
    }
    Timer {
        interval: 33
        repeat: true
        running: App.rich && light.visible && !light.covered && !App.reduced && App.awake
        onTriggered: { silk.time = (silk.time + 0.033) % 20000; silk.place(); }
    }
    ShaderEffect {
        anchors.fill: parent
        readonly property variant source: silk
        opacity: light.glow
        scale: App.reduced ? 1 : 1.03 - 0.03 * light.glow
    }
    Rectangle {
        anchors.fill: parent
        opacity: light.ground
        gradient: Gradient {
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 1; color: "#4d000000" }
        }
    }
}
