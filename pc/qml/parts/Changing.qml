import QtQuick
import QtQuick.Effects
import Kumori

// Words that change into others in the same place: the old ones go soft and faint while the new ones
// come sharp. Changed back on the way, they turn round from where they have got to. At rest it is one
// line of words and nothing more. With Reduce Motion the one fades into the other.
// Where nothing keeps room for the longer one (`flows`), its width goes along with them.
Item {
    id: changing
    property string text
    property string other // what they change into, if it is known: there is room for the longer one from the start
    property real size: Theme.body
    property int weight: Font.Normal
    property color color: Theme.primary
    property real softest: 32 // of the blur, in points
    property real pace: 0.62
    property bool flows: false
    property bool still: false // it is about something else now, which is no change to be seen
    property bool leads: false // they begin at the same place, and not have the same middle
    readonly property real needs: other ? Math.max(one.implicitWidth, two.implicitWidth) : (turn.to ? two : one).implicitWidth
    implicitWidth: flows ? wide.value : needs
    Spring { id: wide; response: App.reduced ? 0.09 : changing.leads ? 0.5 : 0.46; damping: changing.leads ? 1 : 0.76; near: 0.05 }
    onNeedsChanged: if (made) wide.to = needs
    implicitHeight: one.implicitHeight

    onTextChanged: if (still && made) settle(); else sort()
    function settle() { turn.snap(turn.to); (turn.to ? two : one).text = text; wide.snap(needs); }
    property bool made: false
    Component.onCompleted: { one.text = text; two.text = other; wide.snap(needs); made = true; }
    function sort() {
        if (!made) return;
        const here = turn.to ? two : one, there = turn.to ? one : two;
        if (here.text === text) return;
        if (there.text !== text) {
            if (there.opacity > 0.02) return; // not while it can still be read: once it has gone
            there.text = text;
        }
        turn.to = turn.to ? 0 : 1;
    }
    Spring { id: turn; response: App.reduced ? 0.09 : changing.pace; damping: 1; near: 0.002; onValueChanged: changing.sort() }

    Side { id: one; there: 1 - turn.value }
    Side { id: two; there: turn.value }

    // The words as they are, and a soft copy that gives way to them, so that nothing snaps sharp at the end.
    component Side: Item {
        id: side
        property alias text: words.text
        property real there // from 0 to 1
        readonly property bool blurs: App.rich && !App.reduced
        function step(from, to) { const t = Math.max(0, Math.min(1, (there - from) / (to - from))); return t * t * (3 - 2 * t); }
        x: changing.leads ? 0 : changing.flows ? (parent.width - width) / 2 : Math.round((parent.width - width) / 2)
        anchors.verticalCenter: parent.verticalCenter
        scale: changing.flows && !changing.leads && width > 0 ? Math.min(1, parent.width / width) : 1 // never past what is beside them
        implicitWidth: words.implicitWidth
        implicitHeight: words.implicitHeight
        opacity: blurs ? step(0.2, 0.8) : step(0, 1)
        visible: opacity > 0
        Words { id: words; size: changing.size; weight: changing.weight; color: changing.color; opacity: side.blurs ? side.step(0.68, 0.96) : 1 }
        Words {
            visible: opacity > 0 && side.visible
            opacity: side.blurs ? 1 - side.step(0.76, 0.99) : 0
            text: words.text
            size: words.size
            weight: changing.weight
            color: changing.color
            // Drawn no smaller than it is laid out, or its letters come out ragged, and then taken down smoothly.
            layer.enabled: visible
            layer.smooth: true
            layer.textureSize: { const k = Math.max(1, Theme.density); return Qt.size(Math.ceil(width * k), Math.ceil(height * k)); }
            layer.effect: MultiEffect { blurEnabled: true; blurMax: 32; blur: (1 - side.step(0.35, 1)) * changing.softest / 32; autoPaddingEnabled: true }
        }
    }
}
