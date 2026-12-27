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
    readonly property var models: ({ game: "Game’s choice", recommended: "Recommended", k: "Preset K", l: "Preset L", m: "Preset M", order: ["game", "recommended", "k", "l", "m"] })
    readonly property var qualities: ({ game: "Game’s choice", dlaa: "DLAA", quality: "Quality", balanced: "Balanced", performance: "Performance", ultra: "Ultra Performance", order: ["game", "dlaa", "quality", "balanced", "performance", "ultra"] })
    readonly property var frames: ({ game: "Game’s choice", recommended: "Recommended model", x3: "Dynamic, up to 3x", x4: "Dynamic, up to 4x", order: ["game", "recommended", "x3", "x4"] })

    function lines(n) { return n >= 2160 ? "4K" : n + "p"; }
    // The usual name of the closest size: an ultrawide rig may draw 1430 lines.
    function standard(n) { return [2160, 1440, 1080, 720].reduce((a, b) => Math.abs(b - n) < Math.abs(a - n) ? b : a); }
    function nearest(n) { return lines(standard(n)); }
    function bitrate(n) { return n > 0 ? n + " Mbps" : "Automatic"; }
    function minutes(n) { return n <= 0 ? "Off" : n === 60 ? "1 hour" : n + " minutes"; }
    function region(name) { return App.model.regions.some(r => r.name === name) ? name : "Automatic"; }
    function percent(n) { return n + "%"; }
    // In the order given with them: the map itself keeps none.
    function options(names) { return names.order.map(k => ({ value: k, text: names[k] })); }
}
