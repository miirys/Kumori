import QtQuick
import QtQuick.Effects
import Kumori

// A piece of a game page's first screen, riding in the picture on its own link of the chain.
Item {
    id: ride
    property var link
    property bool soft: true
    property real least: 0
    property real fade: 1
    default property alias content: inner.data
    implicitWidth: inner.childrenRect.width
    implicitHeight: inner.childrenRect.height
    opacity: Math.max(least, link.opacity) * fade
    layer.enabled: soft && link.blur > 0.15 && App.rich
    layer.textureSize: Theme.pixels(width, height)
    layer.effect: MultiEffect { blurEnabled: true; blurMax: 8; blur: Math.min(1, ride.link.blur / 5); autoPaddingEnabled: true }
    transform: [
        Scale { xScale: ride.link.scaleX; yScale: ride.link.scaleY },
        Translate { y: ride.link.dy }
    ]
    Item { id: inner; anchors.fill: parent }
}
