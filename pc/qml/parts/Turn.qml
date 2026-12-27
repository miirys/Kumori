import QtQuick
import Kumori

// Draws a page's layer where its Carry has it.
ShaderEffect {
    property Carry carry
    property var source
    readonly property vector3d first: carry ? carry.first : Qt.vector3d(0, 0, 1)
    readonly property vector3d last: carry ? carry.last : first
    readonly property real density: Theme.density
    readonly property real deep: App.reduced || !carry ? 0 : carry.deep
    readonly property real soft: App.reduced || !App.rich || !carry ? 0 : carry.soft
    readonly property size size: Qt.size(width, height)
    fragmentShader: "qrc:/shaders/turn.frag.qsb"
}
