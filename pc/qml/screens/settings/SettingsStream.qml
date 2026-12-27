import QtQuick
import Kumori

PanePage {
    id: page
    title: "Stream"
    readonly property var s: App.settings
    readonly property var rates: [0, 15, 20, 30, 40, 50, 60, 75, 85, 100] // Mbps, 0 is automatic
    function allowed(lines, fps) { return App.player.modeAllowed(lines, fps); }

    Group {
        title: "Picture"
        Entry {
            title: "Resolution"; value: Name.lines(page.s.lines); picks: true
            onClicked: page.host.choose(title, [2160, 1440, 1080, 720].map(n => ({ value: n, text: Name.lines(n), can: page.allowed(n, 60), note: App.player.modeNote(n, 60) })),
                () => page.s.lines, v => { page.s.lines = v; if (!page.allowed(v, page.s.fps)) page.s.fps = page.allowed(v, 120) ? 120 : 60; })
        }
        Entry {
            title: "Frame Rate"; value: page.s.fps + " fps"; picks: true
            onClicked: page.host.choose(title, [240, 120, 60].map(n => ({ value: n, text: n + " fps", can: page.allowed(page.s.lines, n), note: App.player.modeNote(page.s.lines, n) })),
                () => page.s.fps, v => page.s.fps = v)
        }
        Entry {
            title: "Upscaling"; value: Name.upscaling[page.s.upscaling]; picks: true
            onClicked: page.host.choose(title, Name.options(Name.upscaling), () => page.s.upscaling, v => page.s.upscaling = v)
        }
        Entry { title: "HUD Sharpness"; detail: "Clearer menus and text in games, with Ultimate"; toggles: true; on: page.s.hudSharpness; onClicked: page.s.hudSharpness = !page.s.hudSharpness }
    }
    Group {
        title: "Connection"
        Slide {
            width: parent.width; below: true
            title: "Bitrate"; said: Name.bitrate(page.s.bitrate); label: title + ", " + said
            from: 0; to: page.rates.length - 1
            value: page.rates.reduce((best, n, i) => Math.abs(n - page.s.bitrate) < Math.abs(page.rates[best] - page.s.bitrate) ? i : best, 0)
            onMoved: i => page.s.bitrate = page.rates[i]
        }
        Entry {
            title: "Video Codec"; value: Name.codecs[page.s.codec] ?? "Automatic"; picks: true
            onClicked: page.host.choose(title, Name.options(Name.codecs), () => page.s.codec, v => page.s.codec = v)
        }
        Entry { title: "NVIDIA Reflex"; detail: page.s.fps < 120 ? "Works at 120 fps and up" : ""; toggles: true; on: page.s.reflex; onClicked: page.s.reflex = !page.s.reflex }
        Entry {
            visible: App.model.regions.length > 0
            title: "Server Location"; value: Name.region(page.s.region); picks: true
            onClicked: page.host.choose(title, [{ value: "", text: "Automatic" }].concat(App.model.regions.map(r => ({ value: r.name, text: r.name, note: r.ms >= 0 ? Math.round(r.ms) + " ms" : "" }))),
                () => Name.region(page.s.region) === "Automatic" ? "" : page.s.region, v => page.s.region = v)
        }
    }
}
