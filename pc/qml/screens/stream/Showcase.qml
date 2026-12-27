import QtQuick
import Kumori

// The stream held back from the window: from filling it to standing beside the menu, on a screen of
// its own. This draws the ground and the screen, and says where the picture is on the way. It is
// laid out in the window's own pixels, as the picture is.
Item {
    id: showcase
    property bool on: false
    property rect full              // the picture when it fills the window
    property real edge: 0           // how far the menu reaches in, on the stage
    property Item scene             // all of it, and what lies right over that, for the plain change
    property Item cover
    property bool warm: false       // drawn once where nobody sees it, to have the shader ready
    readonly property bool up: far.value !== 0 || far.moving
    readonly property bool changing: before.active
    readonly property bool still: far.value === 1 && !far.moving
    readonly property real share: Math.max(0, Math.min(1, far.value))

    // In the middle of what the menu leaves, on whole pixels.
    readonly property rect place: {
        const side = 60 * Theme.unit, left = edge * Theme.unit;
        const k = Math.min(1, Math.max(0.1, Math.min((width - left - 2 * side) / full.width, (height - 2 * side) / full.height)));
        const w = whole(full.width * k), h = whole(full.height * k);
        return Qt.rect(whole((left + width - w) / 2), whole((height - h) / 2), w, h);
    }
    function whole(v) { return Math.round(v * Theme.ratio) / Theme.ratio; }
    function between(a, b) { return a + (b - a) * far.value; }
    readonly property rect now: Qt.rect(between(full.x, place.x), between(full.y, place.y), between(full.width, place.width), between(full.height, place.height))
    readonly property real scaleX: now.width / full.width
    readonly property real scaleY: now.height / full.height
    readonly property real corner: 20 * Theme.unit * share

    Spring { id: far; response: showcase.on ? 0.56 : 0.46; damping: showcase.on ? 0.84 : 1 }
    onOnChanged: {
        if (!App.reduced || !showcase.visible) { far.to = on ? 1 : 0; return; }
        // With motion reduced one gives way to the other: a last look at how it was fades over it.
        before.active = false;
        before.active = true;
    }
    Loader {
        id: before
        parent: showcase.cover
        anchors.fill: parent
        active: false
        sourceComponent: ShaderEffectSource {
            id: look
            sourceItem: showcase.scene
            live: false
            textureSize: Qt.size(Math.ceil(width * Theme.ratio), Math.ceil(height * Theme.ratio))
            onScheduledUpdateCompleted: { far.snap(showcase.on ? 1 : 0); gone.start(); }
            Component.onCompleted: scheduleUpdate()
            NumberAnimation on opacity { id: gone; running: false; to: 0; duration: 90; onFinished: before.active = false }
        }
    }

    ShaderEffect {
        anchors.fill: parent
        visible: showcase.up || showcase.warm
        // Over the bars of a picture that is not as wide as the window.
        opacity: showcase.up ? Math.min(1, 3 * showcase.share) : 0.002
        // At rest it is drawn once and kept.
        layer.enabled: showcase.still
        layer.textureSize: Qt.size(Math.ceil(width * Theme.ratio), Math.ceil(height * Theme.ratio))
        readonly property size size: Qt.size(width / Theme.unit, height / Theme.unit)
        readonly property rect now: showcase.now
        readonly property vector4d screen: Qt.vector4d(now.x / Theme.unit, now.y / Theme.unit, now.width / Theme.unit, now.height / Theme.unit)
        readonly property real corner: showcase.corner / Theme.unit
        readonly property real bezel: 14 * Math.min(1, 3 * showcase.share)
        fragmentShader: "qrc:/shaders/showcase.frag.qsb"
    }
}
