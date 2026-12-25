import QtQuick
import Kumori

// A shelf's place on a page. The place is always there and always as tall, so the page keeps its
// length: a Column leaves out whatever is not visible. The shelf in it is made shortly before it
// scrolls into sight, a little at a time, and is drawn only while it is on screen.
Item {
    id: slot
    property real at: 0 // how far the page is scrolled
    property alias sourceComponent: loader.sourceComponent
    property alias item: loader.item
    readonly property real onPage: y - at
    readonly property bool seen: onPage < Theme.h && onPage + height > 0

    Loader {
        id: loader
        active: slot.onPage < Theme.h * 2.5 && slot.onPage + slot.height > -Theme.h * 1.5
        asynchronous: !slot.seen
        visible: slot.seen || item && item.activeFocus
    }
}
