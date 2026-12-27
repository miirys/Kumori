import QtQuick
import Kumori

// Something in a list that opens and closes. What is under it goes down to make room for it and
// comes up again.
Item {
    id: fold
    property bool open: false
    property real full: childrenRect.height // how tall it is, open
    property real rests: full               // and how tall once what is in it has settled too
    property real strength: 1
    readonly property real goal: open ? rests : 0
    readonly property alias moving: how.moving
    width: parent ? parent.width : 0
    height: Math.max(0, full * how.value)
    visible: open || height > 0.5
    enabled: open
    clip: how.moving
    opacity: strength * Math.max(0, Math.min(1, how.value * 1.6 - 0.6))
    // The same as the glass around it, which grows and shrinks along.
    Spring { id: how; to: fold.open ? 1 : 0; response: App.reduced ? 0.09 : 0.36; damping: 0.86 }
}
