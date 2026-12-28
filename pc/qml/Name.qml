pragma Singleton
import QtQuick

// What settings are called.
QtObject {
    readonly property var codecs: ({ auto: "Automatic", av1: "AV1", hevc: "HEVC", h264: "H.264", order: ["auto", "av1", "hevc", "h264"] })
    readonly property var audio: ({ auto: "Automatic", stereo: "Stereo", "5.1": "5.1 surround", "7.1": "7.1 surround", order: ["auto", "stereo", "5.1", "7.1"] })
    readonly property var upscaling: ({ standard: "Standard", enhanced: "Enhanced", order: ["standard", "enhanced"] })
    readonly property var corners: ({ topRight: "Top right", topLeft: "Top left", bottomRight: "Bottom right", bottomLeft: "Bottom left", order: ["topRight", "topLeft", "bottomRight", "bottomLeft"] })
    readonly property var vibration: ({ 0: "Off", 50: "Half", 100: "Full" })
    readonly property var stats: ({ off: "Off", compact: "Compact", detailed: "Detailed", order: ["off", "compact", "detailed"] })
    readonly property var modes: ({ balanced: "Balanced", cinematic: "Cinematic", competitive: "Competitive", saver: "Data Saver", order: ["balanced", "cinematic", "competitive", "saver"] })
    readonly property var rates: [360, 240, 120, 60]
    // The DLSS presets NVIDIA has for each: super resolution, ray reconstruction and frame generation.
    readonly property var scaling: ["a", "b", "c", "d", "e", "f", "j", "k", "l", "m"]
    readonly property var rays: ["d", "f"]
    readonly property var framing: ["a", "b"]
    readonly property var qualities: ({ game: "Game’s choice", dlaa: "DLAA", quality: "Quality", balanced: "Balanced", performance: "Performance", ultra: "Ultra Performance", custom: "Custom", order: ["game", "dlaa", "quality", "balanced", "performance", "ultra", "custom"] })
    readonly property var frames: ({ game: "Game’s choice", x3: "Up to 3x", x4: "Up to 4x", x5: "Up to 5x", x6: "Up to 6x", order: ["game", "x3", "x4", "x5", "x6"] })

    function lines(n) { return n >= 2160 ? "4K" : n + "p"; }
    // The usual name of the closest size: an ultrawide rig may draw 1430 lines.
    function standard(n) { return [2160, 1440, 1080, 720].reduce((a, b) => Math.abs(b - n) < Math.abs(a - n) ? b : a); }
    function nearest(n) { return lines(standard(n)); }
    function bitrate(n) { return n > 0 ? n + " Mbps" : "Automatic"; }
    function preset(v) { return v === "game" ? "Game’s choice" : v === "recommended" ? "Recommended" : "Preset " + v.toUpperCase(); }
    function presets(list) { return ["game", "recommended"].concat(list).map(v => ({ value: v, text: preset(v) })); }
    // What the stream is set to as a whole: a mode, a profile that was saved, or neither.
    function mode(v) { return v === "" ? "Custom" : v.startsWith("saved/") ? v.slice(6) : modes[v]; }
    function minutes(n) { return n <= 0 ? "Off" : n === 60 ? "1 hour" : n + " minutes"; }
    function region(name) { return App.model.regions.some(r => r.name === name) ? name : "Automatic"; }
    function percent(n) { return n + "%"; }
    // In the order given with them: the map itself keeps none.
    function options(names) { return names.order.map(k => ({ value: k, text: names[k] })); }
}
