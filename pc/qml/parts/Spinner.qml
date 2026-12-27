import QtQuick
import Kumori

// A ring that turns while something is on its way. Its arc draws out and closes up again as it goes,
// and both of its ends only ever move forward. With less motion it stands still and breathes.
ShaderEffect {
    id: spinner
    property real size: 56
    property color color: Theme.primary
    readonly property real stroke: Math.max(3, size * 0.11)
    readonly property real wave: (1 - Math.cos(clock.elapsedTime * 4)) / 2
    readonly property real turn: App.reduced ? 0.125 : clock.elapsedTime * 0.8 % 1
    readonly property real part: App.reduced ? 0.25 : 0.14 + 0.44 * wave
    width: size
    height: size
    opacity: App.reduced ? 0.6 + 0.4 * wave : 1
    fragmentShader: "qrc:/shaders/spin.frag.qsb"
    FrameAnimation { id: clock; running: spinner.visible }
}
