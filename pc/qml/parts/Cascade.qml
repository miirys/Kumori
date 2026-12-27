import QtQuick
import Kumori

// Draws a page's layer block by block while it comes in, and where its Carry has it.
ShaderEffect {
    property Carry carry
    property var source
    property var cuts: []   // where its blocks end
    property real time: 0
    property point from
    readonly property vector3d first: carry.first
    readonly property vector3d last: carry.last
    readonly property real density: Theme.density
    readonly property real deep: App.reduced ? 0 : carry.deep
    readonly property real soft: App.reduced || !App.rich ? 0 : carry.soft
    readonly property real pace: App.reduced ? 45 : 8.5
    readonly property real lag: App.reduced ? 0 : 0.075
    readonly property size size: Qt.size(width, height)
    function cut(i) { return i < cuts.length ? cuts[i] : 1e4; }
    readonly property vector4d cutsA: Qt.vector4d(cut(0), cut(1), cut(2), cut(3))
    readonly property vector4d cutsB: Qt.vector4d(cut(4), cut(5), cut(6), 1e4)
    fragmentShader: "qrc:/shaders/cascade.frag.qsb"
}
