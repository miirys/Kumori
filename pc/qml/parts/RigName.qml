import QtQuick
import Kumori

// The rig a game is on, by its graphics card: the name cut from glass. As it comes one slow light passes
// over the letters, which hold still. Then it wanders over them, hardly to be noticed, and only with the
// frames that the game brings: it has none drawn itself.
Item {
    id: rig
    property string name
    property bool on: false // it can be seen
    height: 60
    onOnChanged: if (on && !App.reduced) { lead.snap(0); shine.snap(0); lead.to = 1; }
    // One after another, so that it sets off as softly as it lands.
    Spring { id: lead; to: 1; response: 1.6; damping: 1; near: 0.002 }
    Spring { id: shine; to: lead.value; response: 1.6; damping: 1; near: 0.002 }

    Words {
        width: Math.min(implicitWidth + 4, parent.width)
        text: rig.name
        size: 42
        fontSizeMode: Text.HorizontalFit // a long name is a little smaller, not cut
        minimumPixelSize: 30
        weight: Font.Bold
        layer.enabled: true
        layer.textureSize: Theme.pixels(width, height)
        layer.effect: CutLight {
            light: shine.value
            wanders: rig.on && shine.value === 1 && !lead.moving && App.rich && !App.reduced
        }
    }
}
