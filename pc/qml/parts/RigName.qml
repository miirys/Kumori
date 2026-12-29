import QtQuick
import Kumori

// The rig a game is on, by its graphics card: the name cut from glass. As it comes a light goes
// through the letters, once, and nothing in it moves after that.
Item {
    id: rig
    property string name
    property bool on: false // it can be seen
    height: 60
    onOnChanged: if (on && !App.reduced) { shine.snap(0); shine.to = 1; }
    Spring { id: shine; to: 1; response: 1.5; damping: 1; near: 0.002 }

    Words {
        width: Math.min(implicitWidth + 4, parent.width)
        text: rig.name
        size: 42
        fontSizeMode: Text.HorizontalFit // a long name is a little smaller, not cut
        minimumPixelSize: 30
        weight: Font.Bold
        layer.enabled: true
        layer.textureSize: Theme.pixels(width, height)
        layer.effect: ShaderEffect {
            readonly property size size: Qt.size(width, height)
            readonly property real light: shine.value
            fragmentShader: "qrc:/shaders/cut.frag.qsb"
        }
    }
}
