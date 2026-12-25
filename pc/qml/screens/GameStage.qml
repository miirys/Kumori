import QtQuick
import QtQuick.Effects
import Kumori

// The picture of a game's page, drawn over the screen it was opened from so that it can grow out
// of a tile there and go back into it.
Item {
    id: stage
    property var game
    property GameMotion motion
    property var tile: motion.origin // where the tile is now, on the way back
    property real shift: 0 // how far Home was scrolled when its banner was opened
    property bool fromTile: tile.width > 0 && !motion.sinks

    readonly property real g: motion.grow
    readonly property real g1: Math.max(0, Math.min(1, g))
    // A page that comes and goes in place: the picture covers what is there first, and then come
    // the words. Going, the words leave first. Two pages' words are never seen together.
    readonly property real shown: Math.max(0, Math.min(1, motion.presence / 0.55))
    readonly property real spoken: { const t = Math.max(0, Math.min(1, (motion.presence - 0.45) / 0.55)); return t * t * (3 - 2 * t); }
    readonly property rect at: fromTile
        ? Qt.rect(mix(tile.x, 0), mix(tile.y, 0), mix(tile.width, width), mix(tile.height, height))
        : Qt.rect(0, 0, width, height)
    // What the first screen's words are drawn at, inside the picture.
    readonly property real k: fromTile ? mix(tile.width / width, 1) : 1
    function mix(a, b) { return a + (b - a) * g; }

    visible: motion.artVisible
    opacity: motion.sinkOpacity

    Rectangle { anchors.fill: parent; color: "black"; opacity: stage.g1 * stage.shown }

    RectangularShadow {
        x: stage.at.x; y: stage.at.y; width: stage.at.width; height: stage.at.height
        radius: picture.radius
        blur: 60
        offset.y: 30
        color: Qt.rgba(0, 0, 0, 0.5 * (1 - stage.g1) * picture.opacity)
        visible: stage.fromTile && stage.g1 < 0.99
    }
    ShaderEffect {
        id: picture
        x: stage.at.x
        y: stage.at.y
        width: Math.max(1, stage.at.width)
        height: Math.max(1, stage.at.height)
        opacity: stage.fromTile || stage.motion.sinks ? stage.shown * stage.motion.cover : Math.min(stage.shown, stage.g * 1.5)
        fragmentShader: "qrc:/shaders/page.frag.qsb"
        readonly property size size: Qt.size(width, height)
        readonly property real radius: stage.fromTile ? Theme.artRadius * 1.04 * (1 - stage.g1) : 0
        readonly property variant tile: small
        readonly property variant hero: large
        readonly property real tileAspect: small.implicitHeight > 0 ? small.implicitWidth / small.implicitHeight : 0
        readonly property real heroAspect: large.implicitHeight > 0 ? large.implicitWidth / large.implicitHeight : 0
        property real heroAmount: 0
        Behavior on heroAmount { enabled: large.late; NumberAnimation { duration: App.reduced ? 90 : 180; easing.type: Easing.InOutQuad } }
        readonly property real grow: stage.g1
        readonly property real dim: 0.62 * Math.max(0, Math.min(1, stage.motion.below)) * stage.g1
        readonly property real scrolled: App.reduced ? 0 : Math.max(0, stage.motion.scroll)
        readonly property real zoom: App.reduced ? 0 : 0.12 * stage.motion.sinkZoom
        readonly property real rise: ((App.reduced ? 0 : 32 * stage.motion.sinkZoom) + 0.22 * scrolled * stage.g1 + (stage.motion.sinks ? stage.shift * (1 - stage.g1) : 0)) / Theme.h
        readonly property real lean: 0.06 * Math.min(1, scrolled / 900)
        // Home's banner is darker than an open page's picture, and it starts out as that.
        readonly property real scrim: stage.motion.sinks ? 1 - stage.g1 : 0
        readonly property real keep: stage.motion.sinks ? stage.motion.sinkCover : 1
    }
    // The tile's own picture is there from the first frame; the full one covers it when it is in.
    Image { id: small; visible: false; asynchronous: false; source: stage.game ? stage.game.card : ""; sourceSize.width: Math.ceil(587 * 1.04 * Theme.density / 60) * 60 }
    Image {
        id: large
        visible: false
        asynchronous: true
        source: stage.game ? stage.game.hero : ""
        property bool late: false
        sourceSize.width: Math.ceil(Theme.w * Theme.density / 160) * 160
        onStatusChanged: { if (status === Image.Loading) late = true; if (status === Image.Ready) picture.heroAmount = 1; }
        Component.onCompleted: if (status === Image.Ready) picture.heroAmount = 1
    }
}
