import QtQuick
import QtQuick.Effects
import Kumori

// Words that become others in their place: the old ones go out of focus and away, and the new ones
// come into focus where they were. How far that is, is told by whatever makes them change.
Item {
    id: turning
    property string text
    property string before            // what they were, and empty once that is over
    property real along: 1            // 0 the old ones, 1 the new ones
    property color color: Theme.primary
    property real most: Infinity      // how wide they may be
    readonly property bool turns: before !== "" && along < 1
    readonly property bool soft: turns && App.rich && !App.reduced
    implicitWidth: Math.max(now.width, turns ? old.width : 0)
    implicitHeight: now.height

    // How far `along` is from a to b, easing at both ends.
    function part(a, b) { const t = Math.max(0, Math.min(1, (along - a) / (b - a))); return t * t * (3 - 2 * t); }

    component Line: Words {
        anchors.right: parent.right
        width: Math.min(implicitWidth, turning.most)
        color: turning.color
        elide: Text.ElideMiddle
        font.features: ({ "tnum": 1 })
    }
    // The sharp ones are the real words at both ends, so nothing shifts as it starts or is over.
    Line { id: old; visible: turning.turns; text: turning.before; opacity: turning.soft ? 1 - turning.part(0, 0.22) : 1 - turning.part(0, 0.5) }
    Line { id: now; text: turning.text; opacity: !turning.turns ? 1 : turning.soft ? turning.part(0.68, 0.98) : turning.part(0.3, 1) }

    // The same out of focus, and only while they turn.
    component Haze: Item {
        id: haze
        property string text
        property real blur
        anchors.right: parent.right
        width: line.width; height: line.height
        layer.enabled: true
        layer.textureSize: Theme.pixels(width, height)
        layer.effect: MultiEffect { blurEnabled: true; blurMax: 16; blur: haze.blur; autoPaddingEnabled: true }
        Line { id: line; text: haze.text }
    }
    Loader {
        anchors.fill: parent
        active: turning.soft
        sourceComponent: Item {
            Haze { text: turning.before; visible: opacity > 0; blur: turning.part(0, 0.45); opacity: turning.part(0, 0.15) * (1 - turning.part(0.14, 0.46)) }
            Haze { text: turning.text; visible: opacity > 0; blur: 1 - turning.part(0.16, 0.96); opacity: turning.part(0.14, 0.46) * (1 - turning.part(0.74, 1)) }
        }
    }
}
