import QtQuick
import Kumori

// The stream's measurements, in the top right corner like GeForce NOW's own. A number turns amber,
// then red, only when it is bad enough to feel.
Item {
    id: stats
    property bool shown: false
    readonly property var s: App.player.stats
    readonly property string kind: App.settings.stats
    readonly property int latency: s.rttMs > 80 ? 2 : s.rttMs > 40 ? 1 : 0
    readonly property int loss: s.lossPct > 2 ? 2 : s.lossPct > 0.5 ? 1 : 0
    readonly property int slow: App.player.shortfall !== "" ? 1 : 0
    anchors.fill: parent
    Accessible.ignored: true

    function ink(level) { return level === 2 ? Theme.danger : level === 1 ? "#ffc74d" : Theme.primary; }
    function n(v, digits, unit) { return v < 0 ? "--" : Number(v).toLocaleString(Qt.locale(), "f", digits) + (unit ?? ""); }

    Rise {
        on: stats.shown && stats.kind === "compact"
        from: -1
        x: parent.width - width - 36
        y: 34
        width: line.width + 44
        height: 52
        Glass { anchors.fill: parent; radius: 18; tint: 0.8 }
        Row {
            id: line
            x: 22
            anchors.verticalCenter: parent.verticalCenter
            spacing: 24
            Metric { value: stats.n(stats.s.fps, 0); unit: "FPS"; level: stats.slow }
            Metric { value: stats.n(stats.s.rttMs, 0); unit: "ms"; level: stats.latency }
            Metric { value: stats.n(stats.s.lossPct, 1, "%"); unit: "loss"; level: stats.loss }
            Metric { visible: stats.s.height > 0; value: Name.nearest(stats.s.height) }
        }
    }

    // Why the stream runs under its rate. It says so for a few seconds, at most once a minute; the
    // number stays amber after that.
    property double cardAt: 0
    property bool wasShort: false
    Connections {
        target: App.player
        function onShortfallChanged() {
            // The words change with the numbers in them.
            const before = stats.wasShort;
            stats.wasShort = App.player.shortfall !== "";
            if (before || !stats.wasShort || card.on || Date.now() - stats.cardAt < 60000) return;
            stats.cardAt = Date.now();
            why.text = App.player.shortfall;
            below.text = "Below " + stats.s.targetFps + " fps";
            card.on = true;
            cardOver.restart();
        }
    }
    Timer { id: cardOver; interval: 5000; onTriggered: card.on = false }
    Rise {
        id: cardHolder
        on: card.on && stats.shown && stats.kind === "compact"
        from: -1
        x: parent.width - width - 36
        y: 100
        width: 560
        height: card.height
        Glass {
            id: card
            property bool on: false
            width: parent.width
            height: text.height + 32
            radius: 28
            tint: 0.86
            Icon { x: 26; y: 18; name: "warning"; size: 28; color: stats.ink(1) }
            Column {
                id: text
                x: 68
                y: 16
                width: parent.width - 94
                spacing: 4
                Words { id: below; size: Theme.caption; weight: Font.DemiBold }
                Words { id: why; width: parent.width; size: Theme.detail; color: Theme.secondary; wrapMode: Text.WordWrap }
            }
        }
    }

    Rise {
        on: stats.shown && stats.kind === "detailed"
        from: -1
        x: parent.width - width - 30
        y: 28
        width: 400
        height: all.height + 40
        Glass { anchors.fill: parent; radius: 28; tint: 0.82 }
        Column {
            id: all
            x: 24
            y: 20
            width: parent.width - 48
            spacing: 16
            Item {
                width: parent.width
                height: 54
                Row {
                    spacing: 8
                    Words { id: rate; text: stats.n(stats.s.fps, 0); size: 46; weight: Font.Bold; color: stats.ink(stats.slow); font.features: ({ "tnum": 1 }) }
                    Words { anchors.baseline: rate.baseline; text: "of " + stats.s.targetFps + " FPS"; size: 19; weight: Font.DemiBold; color: Theme.tertiary }
                }
                Column {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Words { anchors.right: parent.right; text: stats.s.width > 0 ? stats.s.width + " \u00d7 " + stats.s.height : "Measuring"; size: 22; weight: Font.DemiBold; font.features: ({ "tnum": 1 }) }
                    Words { anchors.right: parent.right; text: stats.s.codec; size: 19; color: Theme.secondary }
                }
            }
            Words { visible: text !== ""; width: parent.width; text: App.player.shortfall; size: 19; color: stats.ink(1); wrapMode: Text.WordWrap }
            Lot {
                title: "Rig"
                rows: [["Graphics Card", App.player.rig || "Not given"]]
            }
            Lot {
                title: "Frames"
                rows: [["On Screen", stats.n(stats.s.fps, 1, " fps"), stats.slow], ["Decoded", stats.n(stats.s.decodedFps, 1, " fps")], ["Target", stats.s.targetFps + " fps"],
                    ["Display Refresh", stats.n(stats.s.refreshHz, 0, " Hz")], ["Frames Dropped", stats.n(stats.s.dropped, 0)]]
            }
            Lot {
                title: "Network"
                rows: [["Latency", stats.n(stats.s.rttMs, 0, " ms"), stats.latency], ["Jitter", stats.n(stats.s.jitterMs, 1, " ms")],
                    ["Packets Lost", stats.n(stats.s.lost, 0) + (stats.s.lost > 0 ? " (" + stats.n(100 * stats.s.lost / (stats.s.received + stats.s.lost), 2, "%)") : ""), stats.loss],
                    ["Bitrate", stats.n(stats.s.mbps, 1, " Mbps")], ["Transport", stats.s.transport || "--"]]
            }
            Lot {
                title: "Video"
                rows: [["Codec", stats.s.codec || "--"], ["Decode Time", stats.n(stats.s.decodeMs, 1, " ms"), stats.s.decodeMs > 16 ? 2 : stats.s.decodeMs > 8 ? 1 : 0], ["Audio", stats.s.audio || "--"]]
            }
        }
    }

    component Metric: Row {
        id: metric
        property string value
        property string unit
        property int level: 0
        spacing: 5
        Words { id: big; text: metric.value; size: Theme.caption; weight: Font.DemiBold; color: stats.ink(metric.level); font.features: ({ "tnum": 1 }) }
        Words { visible: text !== ""; anchors.baseline: big.baseline; text: metric.unit; size: 21; weight: Font.DemiBold; color: Theme.tertiary }
    }
    component Lot: Column {
        id: lot
        property string title
        property var rows
        width: parent ? parent.width : 0
        spacing: 3
        Words { text: lot.title; size: 16; weight: Font.DemiBold; color: Theme.tertiary; bottomPadding: 2 }
        Repeater {
            model: lot.rows.length
            Item {
                required property int index
                readonly property var row: lot.rows[index]
                width: lot.width
                height: 25
                Words { text: parent.row[0]; size: 19; color: Theme.secondary }
                Words { anchors.right: parent.right; text: parent.row[1]; size: 19; color: stats.ink(parent.row[2] ?? 0); font.features: ({ "tnum": 1 }) }
            }
        }
    }
}
