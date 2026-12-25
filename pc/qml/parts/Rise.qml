import QtQuick
import Kumori

// A small panel that slides in from an edge and out by the same way.
Item {
    id: rise
    property bool on: false
    property real from: 1 // 1 below, -1 above
    default property alias content: holder.data
    signal gone()
    implicitWidth: holder.childrenRect.width
    implicitHeight: holder.childrenRect.height
    readonly property real c: Math.max(0, Math.min(1, how.value))
    visible: c > 0.004
    Spring { id: how; to: rise.on ? 1 : 0; response: App.reduced ? 0.09 : rise.on ? 0.5 : 0.4; damping: rise.on && !App.reduced ? 0.8 : 1; onMovingChanged: if (!moving && !rise.on) rise.gone() }
    Item {
        id: holder
        width: parent.width
        height: parent.height
        opacity: rise.c
        scale: App.reduced ? 1 : 0.94 + 0.06 * how.value
        transformOrigin: rise.from > 0 ? Item.Bottom : Item.TopRight
        transform: Translate { y: App.reduced ? 0 : rise.from * (1 - how.value) * (holder.height + 40) }
    }
}
