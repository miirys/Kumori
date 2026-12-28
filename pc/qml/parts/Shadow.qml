import QtQuick
import Kumori

// What a card casts on what lies under it. It looks like Qt's RectangularShadow, which in 6.11 never
// gives back the effect it draws with: a list that is scrolled makes hundreds, and they all stayed.
ShaderEffect {
    property real radius
    property real blur
    property real drop // how far down it falls
    property color color: "black"
    readonly property size size: Qt.size(width, height)
    readonly property point core: Qt.point(width / 2 - blur * 1.8 - 1, height / 2 - blur * 1.8 - 1)
    readonly property real curve: Math.min(Math.max(0, radius - blur * 0.75), Math.min(parent.width, parent.height) / 2 - blur * 0.75)
    readonly property real fall: blur * 2.1 + 1
    x: -blur
    y: drop - blur
    width: parent.width + 2 * blur
    height: parent.height + 2 * blur
    fragmentShader: "qrc:/shaders/shadow.frag.qsb"
}
