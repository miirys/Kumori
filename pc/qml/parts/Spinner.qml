import QtQuick
import Kumori

Item {
    id: spinner
    property real size: 56
    property color color: Theme.primary
    width: size
    height: size
    Item {
        id: petals
        anchors.fill: parent
        property int turn: 0
        // Steps round like the hand of a watch, and only while someone can see it.
        Timer { interval: 100; repeat: true; running: spinner.visible && spinner.opacity > 0; onTriggered: petals.turn = (petals.turn + 1) % 8 }
        Repeater {
            model: 8
            Rectangle {
                required property int index
                width: spinner.size * 0.11
                height: spinner.size * 0.3
                radius: width / 2
                color: spinner.color
                opacity: 0.16 + 0.84 * Math.pow(((index - petals.turn + 7 + 8) % 8) / 7, 1.6)
                x: spinner.size / 2 - width / 2
                transform: Rotation { origin.x: spinner.size * 0.055; origin.y: spinner.size / 2; angle: index * 45 }
            }
        }
    }
}
