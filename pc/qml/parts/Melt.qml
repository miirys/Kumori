import QtQuick
import Kumori

// A game's logo turning into its written name, as one soft shape. Whoever uses it says where each of them
// stands (`from` the logo, `to` the letters of the name) and how far it is; both places may move. Neither is
// ever pressed into the other's shape: they share their left edge and foot, and what reaches further than
// the other comes and goes under a soft edge. Without the logo's picture it does nothing and the name
// stands there by itself.
Item {
    id: melt
    property alias logo: drawn.source
    property alias asked: drawn.sourceSize.width
    property Item name           // the Text it turns into, which this draws while it is on
    property rect ink            // where its letters are in it
    property rect from
    property rect to
    property real turn           // 0 the logo, 1 the name
    property bool on: false
    readonly property bool ready: drawn.status === Image.Ready

    function ease(v) { const t = Math.max(0, Math.min(1, v)); return t * t * (3 - 2 * t); }
    // The logo's colour goes first and comes back last, while it is still sharp. Then both are soft, and one gives way.
    readonly property real tint: 0.4 * ease(turn / 0.45) + 0.6 * ease((turn - 0.35) / 0.3)
    readonly property real mid: (turn - 0.3) / 0.7
    readonly property real cross: ease((mid - 0.3) / 0.4)
    property int lines: 1
    readonly property real bell: ease(mid / 0.26) * ease((1 - mid) / 0.4)
    // A logo has finer lines than the name, so it needs less while it is alone.
    readonly property real blur: (0.24 + 0.12 * Math.min(1, 4 * cross)) * to.height / (1 + 1.35 * (lines - 1)) * bell
    // On the way a logo comes nearer to the name's height, in its own proportions.
    readonly property real size: 1 + (Math.min(Math.max(1, to.width / from.width), Math.sqrt(to.height / from.height)) - 1) * ease((mid + 0.1) / 0.7)
    readonly property real spare: 0.8 * to.height + 4
    readonly property real wide: Math.max(from.width * size, to.width)
    readonly property real high: Math.max(from.height * size, to.height)

    visible: on && turn < 1 && ready
    Image {
        id: drawn
        visible: false
        asynchronous: true
        mipmap: true
    }
    ShaderEffectSource {
        id: written
        readonly property real edge: 0.6 * melt.ink.height / (1 + 0.6 * (melt.lines - 1))
        visible: false
        sourceItem: melt.visible ? melt.name : null
        hideSource: melt.visible
        sourceRect: Qt.rect(melt.ink.x - edge, melt.ink.y - edge, melt.ink.width + 2 * edge, melt.ink.height + 2 * edge)
        textureSize: Theme.pixels(sourceRect.width, sourceRect.height)
        mipmap: true
        smooth: true
    }
    ShaderEffect {
        x: melt.to.x - melt.spare
        y: melt.to.y + melt.to.height - melt.high - melt.spare
        width: melt.wide + 2 * melt.spare
        height: melt.high + 2 * melt.spare
        property var logo: drawn
        property var name: written
        property size size: Qt.size(width * Theme.density, height * Theme.density)
        property vector4d ink: {
            const r = written.sourceRect;
            return Qt.vector4d(written.edge / r.width, written.edge / r.height, melt.ink.width / r.width, melt.ink.height / r.height);
        }
        property size drawnSize: Qt.size(melt.from.width * melt.size * Theme.density, melt.from.height * melt.size * Theme.density)
        property size nameSize: Qt.size(melt.to.width * Theme.density, melt.to.height * Theme.density)
        property real spare: melt.spare * Theme.density
        property real turn: melt.cross
        property real soft: melt.blur * Theme.density
        property real tint: melt.tint
        fragmentShader: "qrc:/shaders/melt.frag.qsb"
    }
}
