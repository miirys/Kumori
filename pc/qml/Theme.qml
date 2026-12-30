pragma Singleton
import QtQuick

// Sizes, type and colour. Everything is laid out in points on a stage at least 1920 by 1080 on a
// television and 2743 by 1543 at a desk, which is then scaled to the window.
QtObject {
    // The stage: how large a point is in the window, and how many points there are.
    property real unit: 1
    property real ratio: 1 // window pixels to screen pixels
    property real w: 1920
    property real h: 1080
    readonly property real density: unit * ratio
    // A layer is drawn at the size it has on screen. At any other its words turn soft while it
    // moves and snap sharp when it lands.
    function pixels(width, height) { return Qt.size(Math.max(1, Math.ceil(width * density)), Math.max(1, Math.ceil(height * density))); }
    // A part of the stage out to whole squares of so many of the screen's dots, but not past its edge.
    function whole(r, dots) {
        const d = density, x = Math.max(0, Math.floor(r.x * d / dots) * dots), y = Math.max(0, Math.floor(r.y * d / dots) * dots);
        return Qt.rect(x / d, y / d, Math.max(dots, Math.min(Math.ceil((r.x + r.width) * d / dots) * dots, Math.round(w * d)) - x) / d,
                       Math.max(dots, Math.min(Math.ceil((r.y + r.height) * d / dots) * dots, Math.round(h * d)) - y) / d);
    }
    // Looked at from a couch, so things are as large as on a television.
    property bool couch: false

    readonly property real safeX: 80
    readonly property real safeY: 60
    readonly property real small: 8
    readonly property real medium: 16
    readonly property real group: 24
    readonly property real gutter: 40
    readonly property real section: 56
    readonly property real clearance: 32
    // How many tiles there are across a page this wide.
    function columns(width) { return Math.max(3, Math.round((width - 2 * safeX + 36) / 520)); }
    function artWidth(width) { const n = columns(width); return Math.floor((width - 2 * safeX - 36 * (n - 1)) / n); }
    function artHeight(width) { return Math.round(artWidth(width) * 9 / 16); }
    // Wide art has the shape of a screen, as a tile has. The page that grows out of the tile asks for
    // the same, so it is there at once.
    function wideSource(height) { return Math.ceil(height * 1.78 * 1.08 * density / 60) * 60; }
    // Which part of it a tile keeps. Most have who they are about right of the middle.
    readonly property real lean: 0.62
    readonly property real artRadius: 16
    readonly property real panelRadius: 24
    readonly property real buttonRadius: 18

    readonly property int hero: 76
    readonly property int title: 57
    readonly property int heading: 48
    readonly property int shelf: 38
    readonly property int callout: 31
    readonly property int body: 29
    readonly property int caption: 25
    readonly property int detail: 23

    readonly property color canvas: "#080808"
    readonly property color panel: "#202020"
    readonly property color placeholder: "#2a2a2e"
    readonly property color primary: "#ffffff"
    readonly property color secondary: "#c5c5c5"
    readonly property color tertiary: "#9a9a9a"
    readonly property color ink: "#121212"
    readonly property color inkSecondary: "#5c5c5c"
    readonly property color inkTertiary: "#8c8c8c"
    readonly property color danger: "#ff6b61"
    readonly property color dangerInk: "#c4161c"
    readonly property color grouped: "#0fffffff"

    function mix(a, b, t) {
        const k = Math.max(0, Math.min(1, t));
        return Qt.rgba(a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k);
    }
}
