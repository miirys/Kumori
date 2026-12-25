import QtQuick
import Kumori

// Rows under one heading.
Column {
    id: group
    property string title
    property int order: 0
    width: parent ? parent.width : 0
    spacing: 4
    Words {
        visible: group.title !== ""
        x: 28
        text: group.title
        size: Theme.caption
        weight: Font.DemiBold
        color: Theme.tertiary
        bottomPadding: 8
        opacity: come.value
        Accessible.role: Accessible.Heading
        Spring { id: come; to: 0; response: App.reduced ? 0.09 : 0.62; damping: 1 }
        Timer { interval: App.reduced ? 1 : 100 + 45 * Math.min(group.order, 10); running: true; onTriggered: come.to = 1 }
    }
}
