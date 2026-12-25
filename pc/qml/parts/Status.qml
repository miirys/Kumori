import QtQuick
import Kumori

// Loading, empty or failed, each with its own words and a way on.
Item {
    id: status
    property string kind: "loading" // "empty", "error"
    property string title
    property string message
    default property alias actions: buttons.data
    readonly property bool hasActions: buttons.children.length > 0

    width: Math.min(1100, Math.max(560, column.implicitWidth + 128))
    height: column.height + 112

    Rectangle { anchors.fill: parent; radius: 32; color: Theme.grouped }
    Column {
        id: column
        anchors.centerIn: parent
        spacing: Theme.group
        Spinner { visible: status.kind === "loading"; anchors.horizontalCenter: parent.horizontalCenter }
        Icon {
            visible: status.kind !== "loading"
            name: status.kind === "error" ? "wifi-x" : "stack"
            size: 60
            color: Theme.secondary
            anchors.horizontalCenter: parent.horizontalCenter
        }
        Words {
            text: status.title
            size: Theme.heading
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            width: Math.min(implicitWidth, 972)
            anchors.horizontalCenter: parent.horizontalCenter
        }
        Words {
            visible: text !== ""
            text: status.message
            color: Theme.secondary
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            lineHeight: 1.15
            width: Math.min(implicitWidth, 880)
            anchors.horizontalCenter: parent.horizontalCenter
        }
        Row {
            id: buttons
            visible: status.hasActions
            spacing: Theme.group
            topPadding: Theme.small
            anchors.horizontalCenter: parent.horizontalCenter
        }
    }
}
