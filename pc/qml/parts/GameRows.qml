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
