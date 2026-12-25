import QtQuick
import Kumori

PanePage {
    id: page
    title: "Stream"
    readonly property var s: App.settings
    function allowed(lines, fps) { return App.player.modeAllowed(lines, fps); }

    Group {
        title: "Picture"
        order: 1
        Entry {
            title: "Resolution"; value: Name.lines(page.s.lines); chevron: true; order: 1
            onClicked: page.host.choose(title, [2160, 1440, 1080, 720].map(n => ({ value: n, text: Name.lines(n), can: page.allowed(n, 60), note: App.player.modeNote(n, 60) })),
                () => page.s.lines, v => { page.s.lines = v; if (!page.allowed(v, page.s.fps)) page.s.fps = page.allowed(v, 120) ? 120 : 60; })
        }
        Entry {
            title: "Frame Rate"; value: page.s.fps + " fps"; chevron: true; order: 2
            onClicked: page.host.choose(title, [240, 120, 60].map(n => ({ value: n, text: n + " fps", can: page.allowed(page.s.lines, n), note: App.player.modeNote(page.s.lines, n) })),
                () => page.s.fps, v => page.s.fps = v)
        }
        Entry {
            title: "Video Codec"; value: Name.codecs[page.s.codec] ?? "Automatic"; chevron: true; order: 3
            onClicked: page.host.choose(title, Name.options(Name.codecs), () => page.s.codec, v => page.s.codec = v)
        }
        Entry {
            title: "Bitrate"; value: Name.bitrate(page.s.bitrate); chevron: true; order: 4
            onClicked: page.host.choose(title, [0, 15, 20, 30, 40, 50, 60, 75, 85, 100].map(n => ({ value: n, text: Name.bitrate(n) })), () => page.s.bitrate, v => page.s.bitrate = v)
        }
        Entry { title: "NVIDIA Reflex"; value: page.s.reflex ? "On" : "Off"; note: page.s.fps < 120 ? "At 120 fps and up" : ""; order: 5; onClicked: page.s.reflex = !page.s.reflex }
        Entry { title: "Stats While Playing"; value: Name.stats[page.s.stats] ?? "Off"; order: 5; onClicked: page.s.cycleStats() }
        Entry { title: "Full Screen While Playing"; value: page.s.fullscreen ? "On" : "Off"; order: 6; onClicked: page.s.fullscreen = !page.s.fullscreen }
    }
    Group {
        title: "Sound"
        order: 3
        Entry {
            title: "Surround Sound"; value: Name.audio[page.s.audioLayout] ?? "Automatic"; chevron: true; order: 7
            readonly property bool wide: page.s.lines > 1080 || page.s.fps > 60
            onClicked: page.host.choose(title, Name.options(Name.audio).map(o => Object.assign(o, { note: !wide && o.value.indexOf(".") > 0 ? "1440p or 120 fps" : "" })), () => page.s.audioLayout, v => page.s.audioLayout = v)
        }
    }
    Group {
        title: "Playtime"
        order: 5
        Entry {
            title: "End Idle Sessions"; value: page.s.idleMinutes > 0 ? "After " + Name.minutes(page.s.idleMinutes) : "Off"; chevron: true; order: 8
            onClicked: page.host.choose(title, [0, 15, 30, 60].map(n => ({ value: n, text: Name.minutes(n), note: n === 30 ? "Default" : "" })), () => page.s.idleMinutes, v => page.s.idleMinutes = v)
        }
    }
    Group {
        title: "Server"
        order: 7
        visible: App.model.regions.length > 0
        Entry {
            title: "Location"; value: Name.region(page.s.region); chevron: true; order: 9
            onClicked: page.host.choose("Server Location", [{ value: "", text: "Automatic" }].concat(App.model.regions.map(r => ({ value: r.name, text: r.name, note: r.ms >= 0 ? Math.round(r.ms) + " ms" : "" }))),
                () => Name.region(page.s.region) === "Automatic" ? "" : page.s.region, v => page.s.region = v)
        }
    }
}
