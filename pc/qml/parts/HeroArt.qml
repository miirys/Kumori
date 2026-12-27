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
    Behavior on opacity { NumberAnimation { duration: App.reduced ? 90 : 900; easing.type: Easing.InOutQuad } }
}
