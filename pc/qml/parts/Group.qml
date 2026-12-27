import QtQuick
import Kumori

// Rows under one heading, on one surface.
Column {
    id: group
    property string title
    property color ground: "#13ffffff" // none on glass, which is a surface already
    default property alias rows: list.data
    readonly property Item surface: face
    readonly property Item lines: list
    width: parent ? parent.width : 0
    spacing: 12
    Words {
        visible: group.title !== ""
        x: 28
        text: group.title
        size: Theme.caption
        weight: Font.DemiBold
        color: Theme.tertiary
        Accessible.role: Accessible.Heading
    }
    Rectangle {
        id: face
        width: parent.width
        height: list.height
        radius: Theme.panelRadius
        color: group.ground
        Column { id: list; width: parent.width }
    }
}
