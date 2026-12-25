import QtQuick
import Kumori

// A line of words that changes: the old one leaves upwards as the new one arrives from below.
Item {
    id: swap
    property string text
    property real size: Theme.body
    property int weight: Font.Normal
    property color color: Theme.primary
    property bool flip: false
    property Words now: flip ? b : a
    implicitWidth: now.implicitWidth
    implicitHeight: a.implicitHeight
    Component.onCompleted: { a.text = text; how.snap(1); }
    onTextChanged: {
        if (now.text === "") { now.text = text; return; }
        flip = !flip;
        now.text = text;
        how.snap(0);
        how.to = 1;
    }
    Spring { id: how; to: 1; response: App.reduced ? 0.09 : 0.45; damping: 1 }
    component Line: Words {
        property real shown
        size: swap.size
        weight: swap.weight
        color: swap.color
        opacity: shown
        visible: opacity > 0.004
        y: App.reduced ? 0 : (this === swap.now ? 1 : -1) * (1 - shown) * height * 0.7
    }
    Line { id: a; shown: swap.now === a ? how.value : 1 - how.value }
    Line { id: b; shown: swap.now === b ? how.value : 1 - how.value }
}
