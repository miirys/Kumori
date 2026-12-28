import QtQuick
import Kumori

// Draws a page's layer row by row while it comes in, where its Carry has it and on the surfaces that
// Folds has.
ShaderEffect {
    property Carry carry
    property Folds folds
    property var source
    property var parts: ({ ends: [], faces: [] }) // of its page
    property bool leaving: false
    property real time: 0
    property real at: 0
    property real room: 0
    property real lead: 0
    property point from
    property real slow: 1 // how much more time it takes than a page of Settings
    readonly property vector3d first: carry.first
    readonly property vector3d last: carry.last
    readonly property real density: Theme.density
    readonly property real deep: App.reduced ? 0 : carry.deep
    readonly property real soft: App.reduced || !App.rich ? 0 : carry.soft
    readonly property real pace: App.reduced ? 60 : 17 / slow
    // However many there are, the last one sets off soon enough.
    readonly property real lag: App.reduced ? 0 : slow * Math.min(0.022, 0.15 / Math.max(1, parts.ends.filter(y => y > at && y < at + height).length))
    readonly property size size: Qt.size(width, height)
    readonly property real bare: leaving ? 1 : 0
    readonly property real foot: parts.foot ?? 1e5
    readonly property point drift: folds ? folds.drift : Qt.point(0, 0)
    readonly property real melt: folds ? folds.melt : 0
    readonly property matrix4x4 faces: folds && !App.reduced ? folds.faces : Qt.matrix4x4(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    readonly property matrix4x4 own: sides(i => i < parts.faces.length && !App.reduced ? parts.faces[i] : [0, 0])
    readonly property matrix4x4 endsA: rows(0)
    readonly property matrix4x4 endsB: rows(16)
    function sides(face) { return Qt.matrix4x4(...Array.from({ length: 16 }, (_, i) => face(i % 8)[i < 8 ? 0 : 1])); }
    function rows(n) { return Qt.matrix4x4(...Array.from({ length: 16 }, (_, i) => parts.ends[n + i] ?? 1e5)); }
    fragmentShader: "qrc:/shaders/cascade.frag.qsb"
}
