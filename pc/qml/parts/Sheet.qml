import QtQuick
import QtQuick.Effects
import Kumori

// A panel of glass over a page, for what is asked or set there. Its buttons are glass as well.
Item {
    id: sheet
    property var behind // a Behind
    property real radius: 48
    property real tint: 0.46
    property bool shadow: true // not over a moving picture, where it is drawn again for every frame
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons } // a press between its buttons is not one outside it
    RectangularShadow { visible: sheet.shadow; anchors.fill: parent; radius: sheet.radius; blur: 110; offset.y: 28; color: "#70000000" }
    Glass {
        anchors.fill: parent
        radius: sheet.radius
        under: sheet.behind?.clear ?? null
        over: sheet.behind?.frost ?? null
        shade: "#0e0e10"
        tint: under ? sheet.tint : 0.97
        most: 0.27
        rim: 1
        reach: 28
    }
}
