import QtQuick
import Kumori

// One page inside the Settings pane: its name, then groups of rows.
Page {
    id: page
    property string title
    property var host             // the Settings screen, for opening pages
    property bool deeper: false  // opened from another page, so there is a way back
    default property alias rows: list.data
    topSpace: 140
    headroom: 170
    bottomSpace: 80

    // Where one of its blocks ends and the next begins, halfway between them.
    readonly property var cuts: {
        const out = [];
        let end = -1;
        for (const c of list.children) {
            if (!c.visible || c.height <= 0) continue;
            if (end >= 0) out.push(topSpace - at + (end + c.y) / 2);
            end = c.y + c.height;
        }
        return out;
    }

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
            width: parent.width
            spacing: 40
            Item {
                visible: page.title !== ""
                width: parent.width
                height: 60
                Press {
                    id: back
                    visible: page.deeper
                    enabled: visible && App.mouse
                    label: "Back"
                    x: 0
                    width: 60
                    height: 60
                    onClicked: page.host.back()
                    Rectangle { anchors.fill: parent; radius: 18; color: back.hovered ? "#2effffff" : "#14ffffff"; Behavior on color { ColorAnimation { duration: 110 } } }
                    Icon { anchors.centerIn: parent; name: "arrow-left"; size: 30 }
                }
                Words { x: back.visible ? 80 : 28; anchors.verticalCenter: parent.verticalCenter; text: page.title; size: Theme.heading; weight: Font.Bold; Accessible.role: Accessible.Heading }
            }
        }
        // One highlight for all its groups, over the rows.
        Glide {
            readonly property Item row: {
                const f = page.focused;
                if (!f || f.glides !== true) return null;
                for (let i = f.parent; i; i = i.parent) if (i === list) return f;
                return null;
            }
            target: row
            on: row !== null && row.lit && page.current
            radius: 18
        }
    }
}
