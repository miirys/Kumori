import QtQuick
import Kumori

// Games cut into rows of cards, for Library and Search.
Column {
    id: rows
    property var games
    property string place
    property Page page
    readonly property int columns: Theme.columns(width)
    readonly property real rowHeight: Theme.medium + Theme.artHeight(width) + Theme.clearance

    // Rows in sight that are not there yet are made beside the frames, all of them at once would hold up several.
    property int awaited: 0
    Timer { interval: 4; repeat: true; running: rows.awaited > 0; onTriggered: App.make(2) }

    Repeater {
        model: Places { count: Math.ceil(rows.games.count / rows.columns) }
        ShelfSlot {
            id: slot
            required property int index
            width: rows.width
            height: rows.rowHeight
            at: rows.page ? rows.page.shelfAt - rows.y : 0
            placed: index === 0 || y > 0
            moving: rows.page && rows.page.moving
            soft: true
            onAwaitedChanged: rows.awaited += awaited ? 1 : -1
            Component.onDestruction: if (awaited) rows.awaited--
            sourceComponent: Shelf {
                width: slot.width
                games: rows.games
                first: slot.index * rows.columns
                most: rows.columns
                place: rows.place
                page: rows.page
            }
        }
    }
}
