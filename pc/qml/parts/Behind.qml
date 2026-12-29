import QtQuick
import QtQuick.Effects
import Kumori

// What panels of glass over a whole page look through: one small copy of the page, and one of that
// out of focus. All the glass on the page shares the two, so a panel full of it costs little more
// than one piece. They are drawn again only when the page changes.
// With an `area` it copies no more than that, finer for the same work.
Item {
    id: behind
    property Item page
    property rect area: Qt.rect(0, 0, 0, 0)
    readonly property bool part: area.width > 0
    property real detail: 0.54 // of an area: the sharp copy's size against the stage
    property int haze: 24 // how far the soft copy is out of focus, more where there are words under the glass
    property real small: 8 // times the soft copy is smaller than what it shows
    property bool levels: true // smaller and smaller copies of that one, for reading it softer
    property bool lean: false // the soft copy is made from the sharp one, so the page is drawn once and not twice
    readonly property rect seen: part ? area : Qt.rect(0, 0, Theme.w, Theme.h)
    // The page may be laid out in the window's pixels.
    readonly property real k: page ? page.width / Theme.w : 1
    readonly property rect from: part ? Qt.rect(area.x * k, area.y * k, area.width * k, area.height * k) : Qt.rect(0, 0, 0, 0)
    readonly property size fine: part ? Qt.size(Math.ceil(area.width * detail), Math.ceil(area.height * detail)) : Qt.size(480, 270)
    readonly property size coarse: Qt.size(Math.ceil(seen.width / small), Math.ceil(seen.height / small))
    readonly property Item clear: App.rich && page ? sharp : null
    readonly property Item frost: App.rich && page ? soft : null
    anchors.fill: parent

    Under { id: sharp; sourceItem: App.rich ? behind.page : null; sourceRect: behind.from; strip: false; seen: behind.seen; mipmap: behind.levels; width: behind.coarse.width; height: behind.coarse.height; textureSize: behind.fine }
    Under { id: rough; sourceItem: behind.lean ? null : sharp.sourceItem; sourceRect: behind.from; strip: false; seen: behind.seen; mipmap: false; width: behind.coarse.width; height: behind.coarse.height; textureSize: behind.coarse }
    MultiEffect {
        id: blurred
        visible: App.rich && !!behind.page
        source: behind.lean ? sharp : rough
        width: behind.coarse.width
        height: behind.coarse.height
        blurEnabled: true
        blurMax: behind.haze
        blur: 1
        autoPaddingEnabled: false
    }
    InStep { of: behind } // what puts it out of focus copies as well
    Under { id: soft; sourceItem: blurred; hideSource: true; seen: behind.seen; edge: 1; mipmap: false; textureSize: behind.coarse }
}
