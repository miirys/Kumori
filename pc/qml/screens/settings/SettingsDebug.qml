import QtQuick
import Kumori

// The numbers behind a stream, for working out what went wrong.
PanePage {
    id: page
    title: "Debug"
    readonly property var s: App.player.stats
    function n(v, digits, unit) { return v < 0 ? "Unavailable" : Number(v).toLocaleString(Qt.locale(), "f", digits) + unit; }
    RegionPing { id: ping }

    Group {
        title: App.player.active ? "Stream Now" : "Last Stream"
        order: 1
        Entry { visible: page.s.width === 0; title: "Stream"; value: "None yet"; order: 1 }
        Repeater {
            model: page.s.width === 0 ? 0 : 14
            Entry {
                required property int index
                readonly property var pair: page.lines[index]
                title: pair[0]
                value: pair[1]
                order: index + 1
            }
        }
        Entry { title: "Server"; value: Name.region(App.settings.region); order: 2 }
    }
    readonly property var lines: [
        ["Picture", s.width + " \u00d7 " + s.height], ["Frame Rate", n(s.fps, 0, " fps")], ["Decoded", n(s.decodedFps, 1, " fps")], ["Target", s.targetFps + " fps"],
        ["Codec", s.codec || "Unknown"], ["Transport", s.transport || "Unknown"], ["Bitrate", n(s.mbps, 1, " Mbps")], ["Latency", n(s.rttMs, 0, " ms")],
        ["Packet Loss", n(s.lossPct, 2, "%")], ["Packets Lost", n(s.lost, 0, "")], ["Jitter", n(s.jitterMs, 1, " ms")], ["Decode Time", n(s.decodeMs, 1, " ms")],
        ["Frames Dropped", n(s.dropped, 0, "")], ["Audio", s.audio || "Unknown"]
    ]
    Group {
        title: "Last Launch"
        order: 3
        Entry { visible: App.player.trace.length === 0; title: "Launch"; value: "None yet"; order: 3 }
        Entry { visible: App.player.trace.length > 0; title: "Steps"; value: App.player.trace.length; order: 3 }
        Entry { visible: App.player.trace.length > 0; title: "Launch Log"; chevron: true; order: 4; onClicked: page.host.open("SettingsLog.qml", {}) }
    }
    Group {
        title: "Region Ping"
        order: 5
        Entry { visible: App.model.regions.length > 0; title: ping.running ? "Testing All Regions\u2026" : ping.rows.length ? "Test Again" : "Test All Regions"; order: 5; onClicked: if (!ping.running) ping.run(App.model.regions) }
        Entry { visible: App.model.regions.length === 0; title: "Regions"; value: "None"; order: 6 }
        Repeater {
            model: ping.rows
            Entry { required property var modelData; title: modelData.name; value: modelData.ms >= 0 ? Math.round(modelData.ms) + " ms" : modelData.ms === -1 ? "No answer" : "\u2026" }
        }
    }
    Group {
        title: "Input"
        order: 7
        Entry { title: "Controllers"; value: App.pads.count ? App.pads.list.map(p => p.name).join(", ") : "None"; order: 7 }
    }
    Group {
        title: "This Computer"
        order: 8
        Entry { title: "System"; value: App.system; order: 8 }
        Entry { title: "Display"; value: App.resolution + ", " + App.refresh; order: 9 }
    }
    Group {
        title: "Build"
        order: 9
        Entry { title: "Version"; value: App.version; order: 10 }
        Entry { visible: App.commit !== ""; title: "Commit"; value: App.commit; order: 10 }
    }
}
