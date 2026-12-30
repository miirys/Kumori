import QtQuick
import Kumori

// A small copy of what lies under glass. It is drawn again only when that changes.
// Drawn small at once it would leave out most of the dots, and as things move, which ones: they flicker
// and shake under the glass. So it is drawn with every second dot of the screen, each of them from four,
// and the graphics card makes the smaller ones from that. The glass reads the one that is as soft as
// `look` says.
ShaderEffectSource {
    id: copy
    property real detail: 0.25 // how fine it looks, against the screen
    property size look: Qt.size(Math.max(16, Math.ceil(seen.width * Theme.density * detail)), Math.max(16, Math.ceil(seen.height * Theme.density * detail)))
    property int apart: look.width > 0.68 * seen.width * Theme.density ? 1 : 2 // how many of the screen's dots to one of its own
    readonly property real level: Math.log2(textureSize.width / look.width) // the smaller one that looks like that
    property bool softens: true // it can also be read softer than that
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
    textureSize: Qt.size(Math.max(16, Math.ceil(seen.width * Theme.density / apart - 0.01)), Math.max(16, Math.ceil(seen.height * Theme.density / apart - 0.01)))
}
