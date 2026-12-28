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
    aside: barWidth

    // Where one of its rows ends and the next begins, and where the surfaces they lie on do, from the
    // top of the page. Only worked out while it is on its way.
    property bool carried: false
    property bool changing: false // rows come and go in it
    readonly property var parts: carried ? measure(list, topSpace) : { ends: [], faces: [] }
    function measure(list, topSpace) {
        const ends = [], faces = [];
        let end = -1;
        const row = (y, height) => { if (end >= 0) ends.push((end + y) / 2); end = y + height; };
        const all = (from, down) => { for (const c of from.children) {
            if (!c.visible || c.height <= 0) continue;
            const y = down + c.y;
            if (c.lays) { all(c.lays, y); continue; } // more of the same inside
            const face = c instanceof Group ? c.surface : c instanceof Rectangle ? c : null;
            if (!face) { row(y, c.height); continue; }
            if (face.height <= 0) { row(y, c.height); continue; }
            const top = face === c ? y : y + face.y;
            if (face !== c && face.y > 0) row(y, face.y - c.spacing);
            faces.push([top, top + face.height]);
            if (face === c) row(y, c.height);
            else for (const r of c.lines.children) if (r.visible && r.height > 0) row(top + r.y, r.height);
        } };
        all(list, topSpace);
        return { ends: ends, faces: faces, foot: end + 80 }; // with the bar beside it
    }
    // The row an item is in, or else the first one in sight.
    function rowAt(item) {
        let y = at + topSpace;
        for (let i = item; i; i = i.parent) if (i === list) y = topSpace + item.mapToItem(list, 0, item.height / 2).y;
        const i = parts.ends.findIndex(e => e > y);
        return y === topSpace ? 0 : i < 0 ? parts.ends.length : i;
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
        Glide { on: page.current; held: page.changing; carried: page.quick; radius: 18 }
    }
}
