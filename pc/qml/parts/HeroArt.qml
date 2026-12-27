import QtQuick
import Kumori

// The banner's art. While another game is being looked at the background shows that one, and this
// steps back so the two never compete.
Art {
    id: hero
    property var game
    readonly property bool mine: !Nav.backdrop || !game || Nav.backdrop.id === game.id
    source: game && game.valid ? (game.hero || game.card) : ""
    scrim: 1
    dissolve: 1
    calm: 1
    lines: Math.ceil(Theme.h * Theme.density / 90) * 90
    crossing: 520
    opacity: mine ? 1 : 0
    visible: opacity > 0
    // Its upper half hides all there is under it, which the graphics card then does not draw at all.
    ShaderEffect {
        width: hero.width
        height: hero.height * part
        visible: hero.opacity === 1 && hero.ready && Nav.page?.opacity === 1
        blending: false
        fragmentShader: hero.fragmentShader
        readonly property real part: 0.5 // below it the dissolve begins
        readonly property color empty: hero.empty
        readonly property size size: hero.size
        readonly property real radius: 0
        readonly property variant under: hero.under
        readonly property variant over: hero.over
        readonly property real underAspect: hero.underAspect
        readonly property real overAspect: hero.overAspect
        readonly property real underAmount: hero.underAmount
        readonly property real overAmount: hero.overAmount
        readonly property real shade: 0
        readonly property real scrim: hero.scrim
        readonly property real dissolve: hero.dissolve
        readonly property real dim: hero.dim
        readonly property real glow: 0
        readonly property point focal: hero.focal
        readonly property real calm: hero.calm
    }
    Behavior on opacity { NumberAnimation { duration: App.reduced ? 90 : 900; easing.type: Easing.InOutQuad } }
}
