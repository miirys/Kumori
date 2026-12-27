import QtQuick
import QtQuick.Effects
import Kumori

// What focus is: a white platter that lifts. In a list it is quiet, a lighter patch of the list.
Item {
    id: platter
    property bool on: false
    property bool quiet: false
    property real radius: Theme.buttonRadius
    readonly property real amount: fade.value
    anchors.fill: parent

    Spring { id: fade; to: platter.on ? 1 : 0; response: App.reduced ? 0.09 : 0.28; damping: 1 }
    RectangularShadow {
        anchors.fill: parent
        radius: platter.radius
        blur: 40
        offset.y: 10
        color: Qt.rgba(0, 0, 0, 0.36 * fade.value)
        visible: fade.value > 0.01 && !App.reduced && !platter.quiet
    }
    Rectangle {
        anchors.fill: parent
        radius: platter.radius
        opacity: Math.min(1, fade.value)
        visible: fade.value > 0.001
        color: platter.quiet ? "#24ffffff" : "#f4f4f4"
    }
}
