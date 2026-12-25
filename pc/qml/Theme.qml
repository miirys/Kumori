pragma Singleton
import QtQuick

// Sizes, type and colour. Everything is laid out in points on a stage at least 1920 by 1080,
// which is then scaled to the window.
QtObject {
    // The stage: how large a point is in the window, and how many points there are.
    property real unit: 1
    property real ratio: 1 // window pixels to screen pixels
    property real w: 1920
    property real h: 1080
    readonly property real density: unit * ratio

    readonly property real safeX: 80
    readonly property real safeY: 60
    readonly property real small: 8
    readonly property real medium: 16
    readonly property real group: 24
    readonly property real gutter: 40
    readonly property real section: 56
    readonly property real clearance: 32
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
