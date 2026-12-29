import QtQuick
import Kumori

// A small copy of what lies under glass. It is drawn again only when that changes.
ShaderEffectSource {
    id: copy
    property real detail: 0.25 // of the size on screen
    property real shown: 1     // how much of it is there, when it lies over another
    property real edge: 0      // how much of it gives way where glass bends
    property rect seen: sourceRect.width > 0 ? sourceRect : sourceItem ? Qt.rect(0, 0, sourceItem.width, sourceItem.height) : Qt.rect(0, 0, 1, 1)
    property bool strip: sourceRect.width > 0 // only a part of a page that moves under it
    visible: false
    live: true
    // The strip under the tabs would draw a page that opens a second time. While one scrolls it has to
    // keep up, or the glass shows what is long gone and jumps when the page stops.
    Binding on live {
        when: copy.strip && ((Nav.motion && Nav.motion.artVisible) || App.player.active)
        value: false
    }
    readonly property InStep step: InStep { of: copy }
    smooth: true
    mipmap: true
    textureSize: Qt.size(Math.max(16, Math.ceil(seen.width * Theme.density * detail)), Math.max(16, Math.ceil(seen.height * Theme.density * detail)))
}
