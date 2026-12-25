pragma Singleton
import QtQuick

// What settings are called.
QtObject {
    readonly property var codecs: ({ auto: "Automatic", av1: "AV1", hevc: "HEVC", h264: "H.264" })
    readonly property var audio: ({ auto: "Automatic", stereo: "Stereo", "5.1": "5.1 surround", "7.1": "7.1 surround" })
    readonly property var stats: ({ off: "Off", compact: "Compact", detailed: "Detailed" })
    readonly property var models: ({ game: "Game's choice", recommended: "Recommended", k: "Preset K", l: "Preset L", m: "Preset M" })
    readonly property var qualities: ({ game: "Game's choice", dlaa: "DLAA", quality: "Quality", balanced: "Balanced", performance: "Performance", ultra: "Ultra Performance" })
    readonly property var frames: ({ game: "Game's choice", recommended: "Recommended model", x3: "Dynamic, up to 3x", x4: "Dynamic, up to 4x" })

    function lines(n) { return n >= 2160 ? "4K" : n + "p"; }
    // The usual name of the closest size: an ultrawide rig may draw 1430 lines.
    function standard(n) { return [2160, 1440, 1080, 720].reduce((a, b) => Math.abs(b - n) < Math.abs(a - n) ? b : a); }
    function nearest(n) { return lines(standard(n)); }
    function bitrate(n) { return n > 0 ? n + " Mbps" : "Automatic"; }
    function minutes(n) { return n <= 0 ? "Off" : n === 60 ? "1 hour" : n + " minutes"; }
    function region(name) { return App.model.regions.some(r => r.name === name) ? name : "Automatic"; }
    function options(names) { return Object.keys(names).map(k => ({ value: k, text: names[k] })); }
}
