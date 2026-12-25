import QtQuick
import Kumori

// Games cut into rows of cards, for Library and Search.
Column {
    id: rows
    property var games
    property string place
    property Page page
    readonly property int columns: Math.max(5, Math.round((width - 2 * Theme.safeX + 36) / 256))
    readonly property real rowHeight: Theme.medium + Math.round(Math.floor((width - 2 * Theme.safeX - 36 * (columns - 1)) / columns) * 1.5) + Theme.clearance

    Repeater {
        model: Math.ceil(rows.games.count / rows.columns)
        ShelfSlot {
            id: slot
            required property int index
            width: rows.width
            height: rows.rowHeight
            at: rows.page ? rows.page.at - rows.y : 0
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
