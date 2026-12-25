import QtQuick
import Kumori

// One page inside the Settings pane: its name, then groups of rows.
Page {
    id: page
    property string title
    property var host             // the Settings screen, for opening pages
    property bool deeper: false  // opened from another page, so there is a way back
    default property alias rows: list.data
    topSpace: 48
    headroom: 120
    bottomSpace: 48

    // Focus from the keys or a controller brings its row into view.
    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: {
        if (!focused || App.mouse || !current) return;
        for (let i = focused.parent; i; i = i.parent) if (i === list) { reveal(focused, 0, 40); return; }
    }

    Item {
        width: parent.width
        height: list.height
        Column {
            id: list
            x: 36
            width: parent.width - 72
            spacing: 44
            Item {
                visible: page.title !== ""
                width: parent.width
                height: 60
                Press {
                    id: back
                    visible: page.deeper
                    enabled: visible && App.mouse
                    label: "Back"
                    x: 16
                    width: 60
                    height: 60
                    onClicked: page.host.back()
                    Rectangle { anchors.fill: parent; radius: 18; color: back.hovered ? "#2effffff" : "#14ffffff"; Behavior on color { ColorAnimation { duration: 110 } } }
                    Icon { anchors.centerIn: parent; name: "arrow-left"; size: 30 }
                }
                Words { x: back.visible ? 98 : 28; anchors.verticalCenter: parent.verticalCenter; text: page.title; size: Theme.heading; weight: Font.Bold; Accessible.role: Accessible.Heading }
            }
        }
    }
}
