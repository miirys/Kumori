import QtQuick
import Kumori

// The stream's measurements, in the corner picked in Settings, the top right like GeForce NOW's own
// if none was: a line of three, or all of them under the name of the rig. Those have a place each, in
// columns that never move, so that a value is found without looking for it. One turns amber, then red,
// only when it is bad enough to feel, and then a sentence takes the line under the name.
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
    readonly property string trouble: App.player.shortfall !== "" ? App.player.shortfall.split(", so the")[0]
        : loss > 0 ? "Parts of the picture are getting lost on the way, so it may break up"
        : latency > 0 ? "It takes a while for your presses to reach the game"
        : decode > 0 ? "This computer is slow to unpack the picture" : ""
    readonly property int worst: App.player.shortfall !== "" ? 1 : Math.max(loss, latency, decode)
    readonly property int hitch: s.longestMs >= 100 ? 2 : s.longestMs >= Math.max(33, 2500 / Math.max(1, s.targetFps)) ? 1 : 0
    readonly property string route: s.transport === "" ? "" : s.transport === "WebRTC" ? "Browser route" : "Native route"
    readonly property string place: App.player.region === "" || route === "" ? App.player.region || route : App.player.region + ", " + route.toLowerCase()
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
    // Three columns with a group each, under a head that keeps to them too. What DLSS does lies below.
    readonly property real pad: 26
    readonly property real gap: 26
    readonly property var cols: [204, 228, 228] // as wide as the longest there is in each
    readonly property real step: 26 // from one line to the next
    readonly property real begins: 107
    readonly property bool dlss: App.player.dlss.length > 0
    readonly property size detailed: Qt.size(column(2) + cols[2] + pad, begins + 5 * step + (dlss ? 62 : 0) + 15)
    function column(i) { return pad + (i > 0 ? cols[0] + gap : 0) + (i > 1 ? cols[1] + gap : 0); }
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
                detail: stats.large ? 0.2 : 0.3
                levels: false
                lean: true
                small: 12 // as soft as 24 of 8, with a step less
                haze: 16
                area: Qt.rect(plate.x - 24, plate.y - 24, body.held.width + 48, body.held.height + 48) // past its edge, where the blur has nothing to go by
            }
            InStep { of: behind }
            Glass {
                anchors.fill: parent
                under: behind.clear
                over: behind.frost
                liquid: true
                shade: "#0e0e10"
                tint: under ? stats.between(0.44, 0.82, bloom.value) : 0.9
                most: 0.27
                rim: 1.1
                reach: stats.between(24, 16, bloom.value)
                radius: stats.between(24, 30, bloom.value)
            }
            Item {
                anchors.fill: parent
                clip: plate.moving || bloom.moving
                opacity: App.reduced ? 1 : Math.max(0, Math.min(1, come.value * 2 - 0.9))

                // The rate is in both, and grows from the one into the other.
                Words {
                    id: aim
                    x: stats.detailed.width - stats.pad - width
                    y: rate.base - baselineOffset
                    visible: opacity > 0.004 && stats.s.targetFps > 0
                    opacity: all.part(0)
                    text: "of " + stats.s.targetFps + " fps"
                    size: 20
                    weight: Font.Medium
                    color: stats.soft
                    font.features: ({ "tnum": 1 })
                }
                Words {
                    id: rate
                    readonly property real ends: stats.between(58, stats.detailed.width - stats.pad - aim.implicitWidth - 8, bloom.value)
                    readonly property real middle: stats.between(24, 42, bloom.value)
                    readonly property real base: middle + (baselineOffset - height / 2) * scale
                    x: ends - width
                    y: middle - height / 2
                    transformOrigin: Item.Right
                    scale: stats.between(22 / 38, 1, bloom.value)
                    text: stats.n(stats.s.fps, 0)
                    size: 38
                    weight: Font.Bold
                    color: stats.ink(stats.slow)
                    font.features: ({ "tnum": 1 })
                }
                Words {
                    id: unit
                    x: rate.ends + 5
                    y: rate.base - baselineOffset * scale
                    transformOrigin: Item.TopLeft
                    scale: 0.82
                    visible: opacity > 0.004
                    opacity: line.opacity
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

                Item {
                    id: all
                    width: stats.detailed.width
                    height: stats.detailed.height
                    visible: bloom.value > 0.02

                    Words {
                        id: rig
                        readonly property bool long: implicitWidth > stats.cols[0] + 20 // so it has the graph's place
                        x: stats.pad
                        y: 42 - rate.height / 2 + rate.baselineOffset - baselineOffset // on one line with the rate, also when it is made to fit
                        width: long ? stats.column(2) - stats.pad - 20 : stats.cols[0] + 20
                        opacity: all.part(2) // the rate has gone past by then
                        text: App.player.rig || "GeForce NOW"
                        size: 38
                        weight: Font.Bold
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 20
                    }
                    FrameGraph {
                        x: stats.column(1)
                        y: 26
                        width: stats.cols[1]
                        height: 32
                        visible: !rig.long
                        opacity: all.part(6)
                        player: App.player
                        pixel: 1 / Theme.density
                    }
                    Item {
                        width: parent.width
                        y: 82
                        opacity: all.part(3)
                        Note { x: stats.pad; width: stats.cols[0] + 20; visible: stats.trouble === ""; text: rig.long ? App.player.region || stats.route : stats.place }
                        Note { x: stats.column(1); width: stats.cols[1]; visible: stats.trouble === ""; text: !rig.long ? "Frame Time" : App.player.region ? stats.route : "" }
                        Note { x: stats.column(2); width: stats.cols[2]; visible: stats.trouble === ""; horizontalAlignment: Text.AlignRight; text: App.player.playedFor }
                        Note { x: stats.pad; width: parent.width - 2 * stats.pad; text: stats.trouble; color: stats.ink(stats.worst) }
                    }

                    Facts {
                        at: 0
                        turn: 3
                        title: "Network"
                        Fact { name: "Latency"; value: stats.n(stats.s.rttMs, 0, " ms"); level: stats.latency }
                        Fact { name: "Jitter"; value: stats.n(stats.s.jitterMs, 1, " ms") }
                        Fact { name: "Packet Loss"; value: stats.lost; level: stats.loss }
                        Fact { name: "Bitrate"; value: stats.n(stats.s.mbps, 0, " Mbps") }
                    }
                    Facts {
                        at: 1
                        turn: 4
                        title: "Picture"
                        Fact { name: "Resolution"; value: stats.s.width > 0 ? stats.s.width + " \u00d7 " + stats.s.height : "\u2013" }
                        Fact { name: "Codec"; value: stats.s.codec || "\u2013" }
                        Fact { name: "Color"; value: stats.s.bits > 0 ? (stats.s.hdr ? "HDR, " : "SDR, ") + stats.s.bits + "-bit" : "\u2013" }
                        Fact { name: "Longest Frame"; value: stats.n(stats.s.longestMs, 0, " ms"); level: stats.hitch }
                    }
                    Facts {
                        at: 2
                        turn: 5
                        title: "This Computer"
                        Fact { name: "Decoder"; value: stats.s.decoder || "\u2013" }
                        Fact { name: "Decoding"; value: stats.n(stats.s.decodeMs, 1, " ms"); level: stats.decode }
                        Fact { name: "Arrival to Draw"; value: stats.n(stats.s.ageMs, 1, " ms") }
                        Fact { name: "Frames Dropped"; value: stats.n(stats.s.dropped, 0) }
                    }
                    Repeater {
                        model: App.player.dlss.length
                        Facts {
                            id: setting
                            required property int index
                            readonly property var about: App.player.dlss[index] ?? ({})
                            at: index
                            y: stats.begins + 5 * stats.step + 12
                            turn: 6
                            title: about.name ?? ""
                            Words { width: parent.width; height: stats.step; text: setting.about.value ?? ""; size: 19; weight: Font.DemiBold }
                        }
                    }
                    // One after another as the glass opens, and all at once when it closes.
                    function part(turn) { return Math.max(0, Math.min(1, stats.large ? 2.6 * bloom.value - 0.75 - 0.14 * turn : 1.8 * bloom.value - 0.8)); }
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
    component Note: Words { y: -height / 2; size: 19; weight: Font.Medium; color: stats.soft }
    component Facts: Column {
        id: facts
        property int at
        property int turn
        property string title
        x: stats.column(at)
        y: stats.begins
        width: stats.cols[at]
        opacity: all.part(turn)
        transform: Translate { y: App.reduced ? 0 : 8 * (1 - facts.opacity) }
        Words { width: parent.width; height: stats.step; text: facts.title; size: 17; weight: Font.Medium; color: "#b0b0b0" }
    }
    component Fact: Item {
        id: fact
        property string name
        property string value
        property int level: 0
        width: parent.width
        height: stats.step
        Words { id: called; anchors.verticalCenter: parent.verticalCenter; text: fact.name; size: 19; weight: Font.Medium; color: stats.soft }
        Words { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, parent.width - called.width - 8); text: fact.value; size: 19; weight: Font.DemiBold; color: stats.ink(fact.level); elide: Text.ElideRight; font.features: ({ "tnum": 1 }) }
    }
}
