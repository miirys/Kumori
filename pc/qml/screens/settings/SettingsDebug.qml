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
        Entry { visible: page.s.width === 0; title: "Stream"; value: "None yet"; told: true }
        Repeater {
            model: page.s.width === 0 ? 0 : 14
            Entry {
                required property int index
                readonly property var pair: page.lines[index]
                title: pair[0]
                told: true
                value: pair[1]
            }
        }
        Entry { title: "Server"; told: true; value: Name.region(App.settings.region) }
    }
    readonly property var lines: [
        ["Picture", s.width + " \u00d7 " + s.height], ["Frame Rate", n(s.fps, 0, " fps")], ["Decoded", n(s.decodedFps, 1, " fps")], ["Target", s.targetFps + " fps"],
        ["Codec", s.codec || "Unknown"], ["Transport", s.transport || "Unknown"], ["Bitrate", n(s.mbps, 1, " Mbps")], ["Latency", n(s.rttMs, 0, " ms")],
        ["Packet Loss", n(s.lossPct, 2, "%")], ["Packets Lost", n(s.lost, 0, "")], ["Jitter", n(s.jitterMs, 1, " ms")], ["Decode Time", n(s.decodeMs, 1, " ms")],
        ["Frames Dropped", n(s.dropped, 0, "")], ["Audio", s.audio || "Unknown"]
    ]
    Group {
        title: "Last Launch"
        Entry { visible: App.player.trace.length === 0; title: "Launch"; value: "None yet"; told: true }
        Entry { visible: App.player.trace.length > 0; title: "Steps"; told: true; value: App.player.trace.length }
        Entry { visible: App.player.trace.length > 0; title: "Launch Log"; chevron: true; onClicked: page.host.open("SettingsLog.qml", {}) }
    }
    Group {
        title: "Region Ping"
        Entry { visible: App.model.regions.length > 0; title: ping.running ? "Testing All Regions\u2026" : ping.rows.length ? "Test Again" : "Test All Regions"; onClicked: if (!ping.running) ping.run(App.model.regions) }
        Entry { visible: App.model.regions.length === 0; title: "Regions"; told: true; value: "None" }
        Repeater {
            model: ping.rows
            Entry { required property var modelData; title: modelData.name; value: modelData.ms >= 0 ? Math.round(modelData.ms) + " ms" : modelData.ms === -1 ? "No answer" : "\u2026" }
        }
    }
    Group {
        title: "Input"
        Entry { title: "Controllers"; told: true; value: App.pads.count ? App.pads.list.map(p => p.name).join(", ") : "None" }
    }
    Group {
        title: "This Computer"
        Entry { title: "System"; told: true; value: App.system }
        Entry { title: "Display"; told: true; value: App.resolution + ", " + App.refresh }
    }
    Group {
        title: "Build"
        Entry { title: "Version"; told: true; value: App.version }
        Entry { visible: App.commit !== ""; title: "Commit"; told: true; value: App.commit }
    }
}
