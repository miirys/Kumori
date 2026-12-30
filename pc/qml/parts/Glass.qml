import QtQuick
import Kumori

// What floats over a picture is glass: the picture shows through it, soft, and bends at its edge.
// Without a picture given in `under`, and for whatever holds a lot of words, it is one calm dark
// surface.
Item {
    id: glass
    property real tint: 0.74
    property real radius: Theme.panelRadius
    property color shade: "#151516"
    property real lift: 0
    property var under: null         // an Under
    property var over: null          // another, over the first
    property real soft: 1.2
    property real rim: 0.8
    property real most: 0.36
    property real open: 0            // how much of the first shows through the second everywhere
    property real glow: 0            // focus, or the pointer: more light in it
    property real reach: 20          // how far in the edge bends, at the most
    property vector4d sheen: Qt.vector4d(0, 0, 0, 0) // the light round its edge, from a Gleam
    // One body of up to three pieces, which run together when they are near.
    property bool liquid: false
    property vector4d shapeA: Qt.vector4d(0, 0, width, height)
    property vector4d shapeB: Qt.vector4d(0, 0, 0, 0)
    property vector4d shapeC: Qt.vector4d(0, 0, 0, 0)
    property point corners: Qt.point(radius, radius)
    property point melt: Qt.point(0, 0)
    // It drains into a point, and its second and third pieces on their own through a slit. `At` is where to
    // and the way from there to the middle; the other how narrow, how much is gone, over what length, the narrowest.
    property vector4d sinkAt: Qt.vector4d(0, 0, 0, 1)
    property vector4d sink: Qt.vector4d(0, 0, 1, 1)
    property vector3d sunk: Qt.vector3d(sink.x, sink.y, 0) // how narrow and how much of the second and third, and how far they are from going with the first
    property vector4d slitAt: Qt.vector4d(0, 0, 0, 1)
    property vector4d slit: Qt.vector4d(0, 0, 1, 1)
    property real aside: 0
    // Where it lies on screen. Reading each step on the way up keeps this true as things move.
    property point nudge: Qt.point(0, 0) // what a transform somewhere above adds
    readonly property point at: {
        let x = nudge.x, y = nudge.y;
        if (under) for (let i = glass; i && i !== Nav.scopeRoot; i = i.parent) { x += i.x; y += i.y; }
        return Qt.point(x, y);
    }

    component Plain: Rectangle {
        property vector4d shape
        visible: !glass.under && shape.z > 0 && shape.w > 0
        x: shape.x; y: shape.y; width: shape.z; height: shape.w
        radius: glass.radius
        color: Theme.mix(Qt.alpha(glass.shade, glass.tint), Qt.rgba(1, 1, 1, glass.tint), glass.lift)
    }
    Plain { shape: glass.shapeA }
    Plain { shape: glass.shapeB; radius: glass.corners.x }
    Plain { shape: glass.shapeC; radius: glass.corners.y }
    Loader {
        anchors.fill: parent
        active: !!glass.under
        sourceComponent: ShaderEffect {
            readonly property var under: glass.under
            readonly property var over: glass.over ?? glass.under
            readonly property real art: glass.over ? glass.over.shown * (1 - glass.open) : 0
            readonly property real edge: glass.over ? glass.over.edge : 0
            readonly property rect seen: glass.under.seen
            readonly property vector4d part: Qt.vector4d((glass.at.x - seen.x) / seen.width, (glass.at.y - seen.y) / seen.height, glass.width / seen.width, glass.height / seen.height)
            readonly property vector4d tint: Qt.vector4d(glass.shade.r, glass.shade.g, glass.shade.b, glass.tint)
            readonly property size size: Qt.size(width, height)
            readonly property point pixel: Qt.point(1 / glass.under.look.width, 1 / glass.under.look.height)
            readonly property vector3d level: Qt.vector3d(glass.under.level, over.level, glass.under.softens ? 1 : 0)
            readonly property real radius: glass.radius
            readonly property real bend: glass.reach
            readonly property real liquid: glass.liquid ? 1 : 0
            readonly property vector4d shapeA: glass.shapeA
            readonly property vector4d shapeB: glass.shapeB
            readonly property vector4d shapeC: glass.shapeC
            readonly property point corners: glass.corners
            readonly property point melt: glass.melt
            readonly property real lift: glass.lift + 0.17 * glass.glow
            readonly property real soft: glass.soft
            readonly property real rim: glass.rim + 0.5 * glass.glow
            readonly property real most: glass.most + 0.1 * glass.glow
            readonly property vector4d sheen: glass.sheen
            readonly property vector4d sinkAt: glass.sinkAt
            readonly property vector4d sink: glass.sink
            readonly property vector3d sunk: glass.sunk
            readonly property vector4d slitAt: glass.slitAt
            readonly property vector4d slit: glass.slit
            readonly property real aside: glass.aside
            fragmentShader: "qrc:/shaders/glass.frag.qsb"
        }
    }
}
