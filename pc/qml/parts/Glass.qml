import QtQuick
import Kumori

// Graphite glass: a dark tint with light catching its top, and no drawn edge.
Rectangle {
    id: glass
    property real tint: 0.74
    color: Qt.rgba(0.075, 0.075, 0.075, tint)
    radius: Theme.panelRadius
    Rectangle {
        anchors.fill: parent
        radius: glass.radius
        gradient: Gradient {
            GradientStop { position: 0; color: "#12ffffff" }
            GradientStop { position: 0.34; color: "#00ffffff" }
        }
    }
}
