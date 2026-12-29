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

    // A hard flick gets to rows that are not there yet, so more time goes into them than Qt gives by itself.
    property int awaited: 0
    Timer { interval: 4; repeat: true; running: rows.awaited > 0; onTriggered: App.make(2) }

    readonly property bool jumps: page && Math.abs(page.to - page.at) > 2 * Theme.h
    readonly property real goal: jumps ? page.to - page.topSpace - y : 0

    // Of all it is asked for at once, Qt makes the last first, and the row about to come into sight would
    // wait for those far away. So they are asked for one at a time, the nearest first.
    property Item making: null
    function next() {
        if (making) return;
        let best = null;
        for (let i = 0; i < places.count; ++i) {
            const s = places.itemAt(i);
            if (s && s.warm && !s.due && (!best || s.away < best.away)) best = s;
        }
        making = best;
        if (best) best.due = true;
    }
    function made(slot) { if (making === slot) { making = null; Qt.callLater(next); } }

    Repeater {
        id: places
        model: Places { count: Math.ceil(rows.games.count / rows.columns) }
        ShelfSlot {
            id: slot
            required property int index
            width: rows.width
            height: rows.rowHeight
            at: rows.page ? rows.page.shelfAt - rows.y : 0
            goal: rows.jumps ? rows.goal : at
            placed: index === 0 || y > 0
            moving: rows.page && rows.page.moving
            onAwaitedChanged: rows.awaited += awaited ? 1 : -1
            property bool due: false
            readonly property real away: bound > 0 ? -1 : Math.max(0, onPage, -onPage - height)
            onSeenChanged: if (seen) due = true
            onWarmChanged: { if (warm) Qt.callLater(rows.next); else { due = false; rows.made(slot); } }
            onItemChanged: if (item) rows.made(slot)
            Component.onCompleted: { if (seen) due = true; Qt.callLater(rows.next); }
            Component.onDestruction: { if (awaited) rows.awaited--; rows.made(slot); }
            sourceComponent: due ? row : null
            Component {
                id: row
                Shelf {
                    width: slot.width
                    games: rows.games
                    first: slot.index * rows.columns
                    most: rows.columns
                    place: rows.place
                    page: rows.page
                    bound: slot.bound
                }
            }
        }
    }
}
