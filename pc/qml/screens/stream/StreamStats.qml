import QtQuick
import Kumori

// The stream's measurements, in the corner picked in Settings, the top right like GeForce NOW's own
// if none was: a line of three, or a short list to read from the name across to its value. A value
// turns amber, then red, only when it is bad enough to feel, and then a sentence says what it means.
// They lie on one piece of glass that comes in over the edge of the screen, opens to its size, and
// changes between its two sizes without going away. It is drawn again with every one of the game's
// pictures, so it copies only what is under it, and small.
Item {
    id: stats
    property Item source    // the game
    property bool shown: false
    property real indent: 0 // what lies over the left of the game
    readonly property var s: App.player.stats
    readonly property string kind: App.settings.stats
    readonly property bool low: App.settings.statsCorner.indexOf("bottom") === 0
    readonly property bool leftward: App.settings.statsCorner.indexOf("Left") > 0
    readonly property int latency: s.rttMs > 80 ? 2 : s.rttMs > 40 ? 1 : 0
    readonly property int loss: s.lossPct > 2 ? 2 : s.lossPct > 0.5 ? 1 : 0
    readonly property int slow: App.player.shortfall !== "" ? 1 : 0
    readonly property int decode: s.decodeMs > 16 ? 2 : s.decodeMs > 8 ? 1 : 0
    readonly property string trouble: App.player.shortfall !== "" ? App.player.shortfall
        : loss > 0 ? "Parts of the picture are getting lost on the way, so it may break up"
        : latency > 0 ? "It takes a while for your presses to reach the game"
        : decode > 0 ? "This computer is slow to unpack the picture" : ""
    readonly property int worst: App.player.shortfall !== "" ? 1 : Math.max(loss, latency, decode)
    readonly property string lost: s.lossPct >= 0 && s.lossPct < 0.05 ? "0%" : n(s.lossPct, 1, "%")
    readonly property color soft: "#d2d2d2" // the game under it may be white
    anchors.fill: parent
    Accessible.ignored: true

    function ink(level) { return level === 2 ? "#ff8f87" : level === 1 ? "#ffc74d" : Theme.primary; }
    function n(v, digits, unit) { return v < 0 ? "\u2013" : Number(v).toLocaleString(Qt.locale(), "f", digits) + (unit ?? ""); }
    function between(a, b, t) { return a + (b - a) * t; }

    readonly property bool on: shown && kind !== "off"
    readonly property bool up: plate.active
    // Room enough for it in its corner, or nothing while it is on its way to another.
    readonly property rect room: {
        if (across.moving || down.moving) return Qt.rect(0, 0, 0, 0);
        const w = Math.max(28, leftward ? indent + 12 : 28) + Math.max(compact.width, detailed.width) + 40, h = 28 + detailed.height + 60;
        return Qt.rect(leftward ? 0 : width - w, low ? height - h : 0, w, h);
    }
    // On its way out it keeps the size and the words it had.
    property bool large: false
    function keep() { if (kind !== "off") large = kind === "detailed"; }
    onKindChanged: keep()
    Component.onCompleted: keep()
    property size compact: Qt.size(250, 48)
    property real listHeight: 260
    readonly property size detailed: Qt.size(App.player.dlss.length > 0 ? 440 : 320, listHeight) // what DLSS has to say is longer
    readonly property size full: large ? detailed : compact

    Spring { id: come; to: stats.on ? 1 : 0; response: App.reduced ? 0.09 : stats.on ? 0.46 : 0.3; damping: stats.on && !App.reduced ? 0.82 : 1 }
    Spring { id: wide; to: stats.on || App.reduced ? stats.full.width : Math.min(150, stats.full.width); response: 0.44; damping: 0.82; near: 0.05 }
    Spring { id: tall; to: stats.on || App.reduced ? stats.full.height : 48; response: 0.4; damping: 0.84; near: 0.05 }
    Spring { id: bloom; to: stats.large ? 1 : 0; response: 0.36; damping: 1 }
    // To another corner it glides.
    Spring { id: across; to: stats.leftward ? 0 : 1; response: 0.5; damping: 0.86 }
    Spring { id: down; to: stats.low ? 1 : 0; response: 0.5; damping: 0.86 }

    Loader {
        id: plate
        readonly property bool moving: come.moving || wide.moving || tall.moving
        active: come.value > 0.004
        width: Math.max(48, wide.value)
        height: Math.max(48, tall.value)
        x: stats.between(Math.max(28, stats.indent + 12), stats.width - width - 28, across.value)
        y: {
            const away = App.reduced ? 0 : (1 - come.value) * (height + 60);
            return stats.between(28 - away, stats.height - height - 28 + away, down.value);
        }
        opacity: App.reduced ? Math.min(1, come.value) : 1
        sourceComponent: Item {
            id: body
            // Its copies keep one size while it changes its own.
            readonly property size held: plate.moving ? Qt.size(Math.max(stats.compact.width, stats.detailed.width) + 32, stats.detailed.height + 32) : Qt.size(plate.width, plate.height)
            Behind {
                id: behind
                page: stats.source
                detail: 0.3
                levels: false
                area: Qt.rect(plate.x - 24, plate.y - 24, body.held.width + 48, body.held.height + 48) // past its edge, where the blur has nothing to go by
            }
            InStep { of: behind }
            Glass {
                anchors.fill: parent
                under: behind.clear
                over: behind.frost
                liquid: true
                shade: "#0e0e10"
                tint: under ? 0.44 : 0.9
                most: 0.27
                rim: 1.1
                reach: 24
                radius: stats.between(24, 30, bloom.value)
            }
            Item {
                anchors.fill: parent
                clip: plate.moving || bloom.moving
                opacity: App.reduced ? 1 : Math.max(0, Math.min(1, come.value * 2 - 0.9))

                // The rate is in both, and grows from the one into the other.
                Words {
                    x: unit.x + unit.width + 6
                    y: unit.y
                    visible: opacity > 0.004 && stats.s.targetFps > 0
                    opacity: Math.max(0, Math.min(1, 1.8 * bloom.value - 0.8))
                    text: "of " + stats.s.targetFps
                    size: 22
                    weight: Font.Medium
                    color: stats.soft
                    font.features: ({ "tnum": 1 })
                }
                Words {
                    id: rate
                    readonly property real ends: stats.between(58, 26 + implicitWidth, bloom.value)
                    readonly property real middle: stats.between(24, 44, bloom.value)
                    readonly property real base: middle + (baselineOffset - height / 2) * scale
                    x: ends - width
                    y: middle - height / 2
                    transformOrigin: Item.Right
                    scale: stats.between(22 / 34, 1, bloom.value)
                    text: stats.n(stats.s.fps, 0)
                    size: 34
                    weight: Font.Bold
                    color: stats.ink(stats.slow)
                    font.features: ({ "tnum": 1 })
                }
                Words {
                    id: unit
                    x: rate.ends + stats.between(5, 7, bloom.value)
                    y: rate.base - baselineOffset * scale
                    transformOrigin: Item.TopLeft
                    scale: stats.between(0.82, 1, bloom.value)
                    text: "fps"
                    size: 22
                    weight: Font.Medium
                    color: stats.soft
                }

                Row {
                    id: line
                    x: 112
                    height: 48
                    spacing: 20
                    visible: opacity > 0.004
                    opacity: Math.max(0, 1 - 2.2 * bloom.value)
                    onWidthChanged: stats.compact = Qt.size(x + Math.ceil(width) + 20, 48)
                    Component.onCompleted: stats.compact = Qt.size(x + Math.ceil(width) + 20, 48)
                    Metric { room: 26; value: stats.n(stats.s.rttMs, 0); unit: "ms"; level: stats.latency }
                    Metric { room: 38; value: stats.lost; unit: "loss"; level: stats.loss }
                }

                Column {
                    id: all
                    x: 26
                    y: 74
                    width: stats.detailed.width - 52
                    visible: bloom.value > 0.02
                    onHeightChanged: stats.listHeight = y + Math.ceil(height) + 20
                    Component.onCompleted: stats.listHeight = y + Math.ceil(height) + 20
                    // The way here.
                    Fact { turn: 0; name: "Latency"; value: stats.n(stats.s.rttMs, 0, " ms"); level: stats.latency }
                    Fact { turn: 0; name: "Jitter"; value: stats.n(stats.s.jitterMs, 1, " ms") }
                    Fact { turn: 1; name: "Packet Loss"; value: stats.lost; level: stats.loss }
                    Fact { turn: 1; name: "Bitrate"; value: stats.n(stats.s.mbps, 1, " Mbps") }
                    Item { width: 1; height: 12 }
                    // What is made of it.
                    Fact { turn: 2; name: "Resolution"; value: stats.s.width > 0 ? stats.s.width + " \u00d7 " + stats.s.height : "\u2013" }
                    Fact { turn: 2; name: "Codec"; value: stats.s.codec || "\u2013" }
                    Fact { turn: 3; name: "Decoding"; value: stats.n(stats.s.decodeMs, 1, " ms"); level: stats.decode }
                    Fact { turn: 3; name: "Frames Dropped"; value: stats.n(stats.s.dropped, 0) }
                    Item { visible: App.player.rig !== ""; width: 1; height: 12 }
                    Fact { turn: 4; name: "Rig"; value: App.player.rig; visible: value !== "" }
                    Item { visible: App.player.dlss.length > 0; width: 1; height: 12 }
                    Repeater {
                        model: App.player.dlss.length
                        Fact { required property int index; readonly property var about: App.player.dlss[index] ?? ({}); turn: 5; name: about.name ?? ""; value: about.value ?? "" }
                    }
                    Words {
                        visible: text !== ""
                        opacity: all.part(5)
                        topPadding: 10
                        width: parent.width
                        text: stats.trouble
                        size: 19
                        weight: Font.Medium
                        color: stats.ink(stats.worst)
                        wrapMode: Text.WordWrap
                    }
                    // One after another as the glass opens, and all at once when it closes.
                    function part(turn) { return Math.max(0, Math.min(1, stats.large ? 2.4 * bloom.value - 0.7 - 0.14 * turn : 1.8 * bloom.value - 0.8)); }
                }
            }
        }
    }

    // As wide as it gets, so that nothing beside it shifts as it counts.
    component Metric: Row {
        id: metric
        property real room
        property string value
        property string unit
        property int level: 0
        spacing: 5
        anchors.verticalCenter: parent.verticalCenter
        Words { id: big; width: Math.max(metric.room, implicitWidth); horizontalAlignment: Text.AlignRight; text: metric.value; size: 22; weight: Font.Bold; color: stats.ink(metric.level); font.features: ({ "tnum": 1 }) }
        Words { anchors.baseline: big.baseline; text: metric.unit; size: 18; weight: Font.Medium; color: stats.soft }
    }
    component Fact: Item {
        id: fact
        property int turn
        property string name
        property string value
        property int level: 0
        width: all.width
        height: 31
        opacity: all.part(turn)
        transform: Translate { y: App.reduced ? 0 : 8 * (1 - fact.opacity) }
        Words { id: called; anchors.verticalCenter: parent.verticalCenter; text: fact.name; size: 20; weight: Font.Medium; color: stats.soft }
        Words { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, parent.width - called.width - 20); text: fact.value; size: 20; weight: Font.DemiBold; color: stats.ink(fact.level); elide: Text.ElideRight; font.features: ({ "tnum": 1 }) }
    }
}
