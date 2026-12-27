import QtQuick
import Kumori

// The game's own art behind the waiting and ended screens, held still and dimmed.
Item {
    Rectangle { anchors.fill: parent; color: Theme.canvas }
    Art { anchors.fill: parent; opacity: 0.55; calm: 1; source: App.player.game.valid ? App.player.game.hero || App.player.game.card : ""; drawn: Theme.w }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#d9080808" }
            GradientStop { position: 0.62; color: "#00080808" }
        }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.5; color: "#00080808" }
            GradientStop { position: 1; color: "#e6080808" }
        }
    }
}
