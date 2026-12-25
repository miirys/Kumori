import QtQuick
import QtQuick.Effects
import Kumori

// What focus is: a white platter that lifts.
Item {
    id: platter
    property bool on: false
    property real radius: Theme.buttonRadius
    readonly property real amount: fade.value
    anchors.fill: parent

    Spring { id: fade; to: platter.on ? 1 : 0; response: App.reduced ? 0.09 : 0.24; damping: 1 }
    RectangularShadow {
        anchors.fill: parent
        radius: platter.radius
        blur: 52
        offset.y: 14
        color: Qt.rgba(0, 0, 0, 0.5 * fade.value)
        visible: fade.value > 0.01 && !App.reduced
    }
    Rectangle {
        anchors.fill: parent
        radius: platter.radius
        opacity: Math.min(1, fade.value)
        visible: fade.value > 0.001
        gradient: Gradient {
            GradientStop { position: 0; color: "#fafafa" }
            GradientStop { position: 1; color: "#e3e3e3" }
        }
    }
}
