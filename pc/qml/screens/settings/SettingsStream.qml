import QtQuick
import Kumori

PanePage {
    id: page
    title: "Stream"
    readonly property var s: App.settings
    readonly property var rates: [0, 15, 20, 30, 40, 50, 60, 75, 85, 100] // Mbps, 0 is automatic
    readonly property string plan: App.model.plan + App.model.tier // what the plan allows is asked again with it
    function allowed(lines, fps) { return App.player.modeAllowed(lines, fps); }

    readonly property bool saved: s.streamMode.startsWith("saved/")
    function about(v) { return Name.lines(v.lines) + ", " + v.fps + " fps"; }
    function use(v) {
        if (v === "") s.useCustom();
        else if (v.startsWith("saved/")) s.useProfile(v.slice(6));
        else App.player.useMode(v);
    }

    Group {
        Entry {
            title: "Mode"; value: Name.mode(page.s.streamMode); picks: true
            onClicked: page.host.choose(title, Name.modes.order.map(m => ({ value: m, text: Name.modes[m], note: page.about(App.player.streamFor(m)) }))
                .concat(page.s.streamProfiles.map(n => { const v = page.s.profile(n), can = page.allowed(v.lines, v.fps); return { value: "saved/" + n, text: n, can: can, note: can ? "" : App.player.lockedNote() }; }), page.s.streamMode === "" || page.s.hasCustom() ? [{ value: "", text: "Custom" }] : []),
                () => page.s.streamMode, v => page.use(v))
        }
        Fold { open: page.s.streamMode === ""; Entry { title: "Save as Profile\u2026"; onClicked: page.host.ask("ProfileSheet.qml") } }
        Fold { open: page.saved; Entry { title: "Delete Profile\u2026"; danger: true; onClicked: {
            const name = Name.mode(page.s.streamMode);
            page.host.ask("Confirm.qml", { question: "Delete \u201c" + name + "\u201d?", about: "The stream settings stay as they are.", yes: "Delete" }, () => page.s.deleteProfile(name));
        } } }
    }
    Group {
        title: "Picture"
        Entry {
            title: "Resolution"; value: Name.lines(page.s.lines); picks: true
            detail: App.player.heldTo === "" ? "" : App.model.plan === "known" ? "Your plan plays this in " + App.player.heldTo : "Games start in " + App.player.heldTo + " until your membership is known"
            onClicked: page.host.choose(title, [2160, 1440, 1080, 720].map(n => ({ value: n, text: Name.lines(n), can: page.allowed(n, 60), note: App.player.modeNote(n, 60) })),
                () => page.s.lines, v => { page.s.lines = v; page.s.fps = App.player.rateFor(v, page.s.fps); })
        }
        Entry {
            title: "Frame Rate"; value: page.s.fps + " fps"; picks: true
            onClicked: page.host.choose(title, Name.rates.map(n => ({ value: n, text: n + " fps", can: page.allowed(page.s.lines, n), note: App.player.modeNote(page.s.lines, n) })),
                () => page.s.fps, v => page.s.fps = v)
        }
        Entry {
            title: "Upscaling"; value: Name.upscaling[page.s.upscaling]; picks: true
            onClicked: page.host.choose(title, Name.options(Name.upscaling), () => page.s.upscaling, v => page.s.upscaling = v)
        }
        Entry {
            readonly property bool can: { page.plan; return App.player.finerHudAllowed(); }
            title: "HUD Sharpness"; toggles: true; on: can && page.s.hudSharpness; enabled: can
            detail: can ? "Clearer menus and text in games, with Ultimate" : (page.plan, App.player.lockedNote())
            onClicked: page.s.hudSharpness = !page.s.hudSharpness
        }
        Entry {
            readonly property bool can: { page.plan; return App.player.hdrAllowed(); }
            visible: App.offersHdr
            title: "HDR"; toggles: true; on: can && page.s.hdr; enabled: can
            detail: !can ? (page.plan, App.player.lockedNote()) : !App.showsHdr ? "Turn on HDR for this display in your system settings" : page.s.codec !== "auto" && page.s.codec !== "hevc" ? "Needs the Automatic or HEVC video codec" : ""
            onClicked: page.s.hdr = !page.s.hdr
        }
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
