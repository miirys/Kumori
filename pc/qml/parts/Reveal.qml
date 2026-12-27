import QtQuick
import QtQuick.Effects
import Kumori

// A piece of a page's lower sections: dim, low and soft until the player comes near.
Item {
    id: reveal
    property GameMotion motion
    property int section: 0
    property int item: -1
    default property alias content: inner.data
    readonly property real p: how.value
    readonly property real c: Math.max(0, Math.min(1, p))
    readonly property bool heading: item < 0
    implicitWidth: inner.childrenRect.width
    implicitHeight: inner.childrenRect.height
    opacity: (heading ? 0.62 : 0.28) + (heading ? 0.38 : 0.72) * c
    scale: heading ? 1 : 0.96 + 0.04 * p
    transform: Translate { y: (1 - reveal.p) * (reveal.heading ? 70 : 110) }
    layer.enabled: !heading && c < 0.99 && App.rich
    layer.textureSize: Theme.pixels(width, height)
    layer.effect: MultiEffect {
        blurEnabled: true
        blurMax: 16
        blur: Math.pow(1 - reveal.c, 1.3)
        saturation: reveal.c - 1
        brightness: -0.3 * (1 - reveal.c)
    }
    SectionReveal { id: how; motion: reveal.motion; section: reveal.section; item: reveal.item }
    Item { id: inner; anchors.fill: parent }
}
