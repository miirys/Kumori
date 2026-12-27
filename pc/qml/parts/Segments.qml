import QtQuick
import Kumori

// A few choices side by side, the one in use under a drop of glass that flows to the next, as in
// the tab bar. The arrows go from one to the next, and the pointer can take the drop along.
Press {
    id: segments
    property var options: []      // value, text, can
    property var value
    property real each: 0         // the width of one, else as wide as the longest needs
    property real textSize: Theme.caption
    signal picked(var v)
    readonly property int index: options.findIndex(o => o.value === value)
    readonly property real one: each > 0 ? each : widest + 40
    property real widest: 40
    implicitWidth: options.length * one + 8
    implicitHeight: 64
    width: implicitWidth
    height: implicitHeight

    // To the next one that can be had. False at the end.
    function step(by) {
        for (let i = index + by; i >= 0 && i < options.length; i += by) if (options[i].can !== false) { picked(options[i].value); return true; }
        return false;
    }

    Accessible.role: Accessible.PageTabList
    readonly property bool byKeys: lit && !App.mouse
    Keys.onLeftPressed: e => { e.accepted = step(-1); }
    Keys.onRightPressed: e => { e.accepted = step(1); }
    onClicked: if (byKeys && !step(1)) { const f = options.find(o => o.can !== false); if (f) picked(f.value); }

    property var under: null      // the picture it lies over, and another over that
    property var over: null
    readonly property int at: near(pointer.position.x) // the one the pointer is on
    function near(x) { return Math.max(0, Math.min(options.length - 1, Math.floor((x - 4) / one))); }

    // A groove in the glass around it.
    Rectangle { anchors.fill: parent; radius: height / 2; color: segments.under ? "#38000000" : "#14ffffff" }
    Platter { id: platter; on: segments.byKeys; quiet: true; radius: segments.height / 2 }
    Lens {
        id: drop
        readonly property real start: grab.held ? Math.max(4, Math.min(segments.width - 4 - segments.one, grab.mouseX - grab.off)) : 4 + Math.max(0, segments.index) * segments.one
        visible: placed && segments.index >= 0
        inset: 4
        span: Qt.point(start, start + segments.one)
        lit: segments.byKeys || App.mouse && segments.hovered && segments.at === segments.index
        held: grab.held
        under: segments.under
        over: segments.over
    }
    Row {
        x: 4
        y: 4
        Repeater {
            model: segments.options.length
            Item {
                id: part
                required property int index
                readonly property var option: segments.options[index] ?? ({ text: "" })
                readonly property bool can: option.can !== false
                readonly property real on: segments.index < 0 ? 0 : Math.max(0, 1 - Math.abs((drop.middle - 4) / segments.one - 0.5 - index))
                width: segments.one
                height: segments.height - 8
                Accessible.role: Accessible.RadioButton
                Accessible.name: option.text
                Accessible.checked: index === segments.index
                Spring { id: near; to: segments.hovered && segments.at === part.index && part.can && App.mouse ? 1 : 0; response: App.reduced ? 0.09 : 0.22; damping: 1 }
                Words {
                    id: words
                    anchors.centerIn: parent
                    text: part.option.text
                    size: segments.textSize
                    weight: Font.DemiBold
                    color: Theme.mix(Theme.secondary, Theme.primary, Math.max(part.on, near.value))
                    scale: 1 + 0.07 * part.on * drop.up // as seen through the drop
                    opacity: part.can ? 1 : 0.35
                    onImplicitWidthChanged: segments.widest = Math.max(segments.widest, Math.ceil(implicitWidth))
                    Component.onCompleted: segments.widest = Math.max(segments.widest, Math.ceil(implicitWidth))
                }
            }
        }
    }
    MouseArea {
        id: grab
        anchors.fill: parent
        preventStealing: true
        property bool held: false
        property real off: 0
        property real start: 0
        onPressed: e => { start = e.x; off = e.x - drop.from; }
        onPositionChanged: e => { if (pressed && !held && segments.index >= 0 && off >= 0 && off <= segments.one && Math.abs(e.x - start) > 6) held = true; }
        onReleased: e => {
            if (!held && !contains(Qt.point(e.x, e.y))) return; // let go outside, which takes it back
            const o = segments.options[held ? segments.near(e.x - off + segments.one / 2) : segments.near(e.x)];
            held = false;
            if (o && o.can !== false && o.value !== segments.value) segments.picked(o.value);
        }
        onCanceled: held = false
    }
}
