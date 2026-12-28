import QtQuick
import Kumori

// A row of cards. It slides by whole places, so it always ends at the safe edge: the cards it moves
// past there are gone by then.
Item {
    id: shelf

    property string title
    property var games          // a GameList
    property int first: 0
    property int most: 1000
    property string place       // names its tiles
    property Page page

    readonly property int columns: Theme.columns(width)
    readonly property real posterWidth: Theme.artWidth(width)
    readonly property real gap: (width - 2 * Theme.safeX - posterWidth * columns) / (columns - 1)
    readonly property real posterHeight: Theme.artHeight(width)
    readonly property real pitch: posterWidth + gap
    readonly property int count: { games.count; return Math.max(0, Math.min(most, games.count - first)); }
    readonly property real headHeight: title ? heading.height + Theme.group : Theme.medium
    readonly property real rest: count * pitch - gap
    readonly property real room: width - 2 * Theme.safeX
    // The places on screen or about to be. They change once for each place it slides and not on every
    // frame, so the cards far along a long row cost nothing.
    readonly property int from: Math.floor((slide.value - Theme.safeX - posterWidth) / pitch)
    readonly property int till: Math.ceil((slide.value - Theme.safeX + width + posterWidth) / pitch) - 1
    // At rest, those that one turn would bring are made as well, a little at a time.
    property int ahead: 0
    Timer { interval: 250; running: !shelf.out && !slide.moving && since.time >= since.end && !Nav.scrolling && (over.hovered || activeFocus); onTriggered: shelf.ahead = shelf.till + shelf.columns }
    property int openIndex: -1
    property int current: 0
    property int revision: 0
    readonly property int heldIndex: {
        revision;
        const m = Nav.motion;
        if (!m || !m.artVisible || m.source.indexOf(place + "|") !== 0) return -1;
        for (let i = 0; i < count; ++i) if (place + "|" + games.at(first + i).id === m.source) return i;
        return -1;
    }

    // ---- Coming into sight ----

    // A row that comes in resolves in its own time, however fast the page brings it: its cards rise
    // into place one after the other, and sharpen last. One that leaves just goes: the edge of the
    // window melts whatever part of it lies there (`fold`).
    property real edge: 0
    property point fold: Qt.point(120, 1e4) // where it lies from the top and the foot of the window
    readonly property bool out: Math.abs(edge) >= 1
    // Worked out once for all of its cards: how the window's edges melt their pictures, and their letters.
    readonly property vector3d melt: Qt.vector3d(fold.x, fold.y, App.reduced || !App.rich ? 0 : 1)
    readonly property real letters: {
        const q = Math.max(0, Math.min(1, Math.min((fold.x + posterHeight * 0.6) / 120, (fold.y - posterHeight * 0.9) / 84)));
        return q * q * (3 - 2 * q);
    }
    property bool known: false // it has come in before, and does so with less ado
    property bool light: false
    property int side: 1 // where it came in, -1 for the top
    property real late: 0
    property bool begun: false
    // In a rush a row would be past before it had begun, so there it is to be seen from the start.
    readonly property real rush: page && !out && !App.reduced ? Math.min(1, Math.abs(page.haste) / 260) : 0
    readonly property real pace: App.reduced ? 26 : light ? 14 : 11
    Clock {
        id: since
        // While the page still rushes it holds back a little, and finishes just after the page has.
        rate: 1 / (1 + 0.43 * shelf.rush)
        end: shelf.late + (App.reduced ? 0.4 : shelf.light ? 0.7 : 0.85)
        onDone: shelf.known = true
    }
    function begin() {
        if (begun || !visible) return;
        begun = true;
        if (out) return;
        // There when the page is, and not brought in by it.
        late = App.reduced ? 0 : 0.15 * (1 - rush) * Math.max(0, Math.min(1, mapToItem(Nav.scopeRoot, 0, 0).y / Theme.h));
        since.start(0.12 * rush);
    }
    onOutChanged: {
        if (!begun) return;
        if (out) { if (since.time > 0.3) known = true; since.reset(); return; }
        late = 0;
        light = known;
        side = edge < 0 ? -1 : 1;
        since.start(page && !App.reduced ? 0.12 * Math.min(1, Math.abs(page.haste) / 260) : 0);
    }
    onVisibleChanged: if (visible) begin()
    Component.onCompleted: begin()

    readonly property bool still: !out && since.time >= since.end // nothing of it is
    // How much of a card that lies `left` is still to come.
    function veil(left) {
        if (out) return 1;
        if (since.time >= since.end) return 0;
        const t = pace * Math.max(0, since.time - late - (App.reduced ? 0 : 0.032 * Math.max(0, Math.min(columns, left / pitch))));
        return (light ? 0.62 : 1) * (1 + t) * Math.exp(-t);
    }
    // How much of its picture is there. One that comes in is there at once, only out of focus, or a
    // quick flick goes past empty rows.
    function there(left) {
        if (out) return 0;
        if (since.time >= since.end) return 1;
        const t = 24 * Math.max(0, since.time - late - (App.reduced ? 0 : 0.012 * Math.max(0, Math.min(columns, left / pitch)))), a = (1 + t) * Math.exp(-t);
        return 1 - a * a;
    }

    // The others in the row step back a touch while one is up.
    readonly property alias hush: back.value
    Spring { id: back; to: shelf.openIndex >= 0 && !App.reduced ? 1 : 0; response: 0.5; damping: 1; near: 0.002 }

    // Where the pointer is, a little behind it. One light for the whole row, so it goes from card to
    // card with the pointer.
    readonly property alias eyeX: ex.value
    readonly property real eyeY: ey.value - headHeight
    Spring { id: ex; response: 0.2; damping: 1; near: 0.2 }
    Spring { id: ey; response: 0.2; damping: 1; near: 0.2 }

    activeFocusOnTab: count > 0
    implicitHeight: headHeight + posterHeight + Theme.clearance
    height: implicitHeight
    Accessible.role: Accessible.List
    Accessible.name: title

    Connections {
        target: shelf.games
        function onModelReset() {
            shelf.revision++;
            shelf.openIndex = -1;
            shelf.current = shelf.heldIndex >= 0 ? shelf.heldIndex : Math.min(shelf.current, Math.max(0, shelf.count - 1));
            Qt.callLater(shelf.found);
        }
    }

    // The card that was open may still be, with another game on it.
    function found() {
        for (let i = 0; i < count; ++i) { const c = cards.itemAt(i); if (c && c.card && c.card.open) { openIndex = i; show(i); return; } }
    }

    // ---- Moving along it ----

    // Where a card's left edge ends up on screen, once the row has settled.
    function leftOf(i) { return Theme.safeX + i * pitch - slide.to; }

    function landFrom(from, key) {
        if (count === 0) return false;
        const x = Nav.column >= 0 && key !== Qt.Key_Tab ? Nav.column : from / Theme.unit;
        let best = 0, least = 1e9;
        for (let i = 0; i < count; ++i) {
            const d = Math.abs(leftOf(i) - x);
            if (leftOf(i) > -1 && d < least) { least = d; best = i; }
        }
        go(best, true);
        return true;
    }
    function go(i, landing) {
        current = i; // which also makes the card, if it was too far away to be there
        const c = cards.itemAt(i);
        if (!c || !c.card) return;
        show(i);
        if (!landing || Nav.column < 0) Nav.column = leftOf(i);
        c.card.forceActiveFocus(Qt.OtherFocusReason);
        if (page) page.reveal(shelf, 0, 0);
    }
    // Slides just far enough for card `i` to lie inside the safe edges.
    function show(i) {
        const left = i * pitch;
        const end = Math.max(0, rest - room);
        let to = slide.to;
        if (left < to) to = left;
        if (left + posterWidth > to + room) to = left + posterWidth - room;
        to = Math.max(0, Math.min(end, to));
        if (to === slide.to) return;
        slide.to = to;
        if (App.mouse) App.still(); // what it brings under the pointer was not pointed at
    }
    readonly property bool canTurnBack: slide.value > 1
    readonly property bool canTurnOn: slide.value < rest - room - 1
    function turn(by) {
        const page = Math.max(1, columns - 1) * pitch;
        slide.to = Math.max(0, Math.min(Math.max(0, rest - room), Math.round((slide.to + by * page) / pitch) * pitch));
    }
    function settle() { if (openIndex < 0) slide.to = Math.max(0, Math.min(Math.max(0, rest - room), slide.to)); }

    onActiveFocusChanged: if (activeFocus && !App.mouse) go(current, false)
    Keys.onPressed: e => {
        if (e.key !== Qt.Key_Left && e.key !== Qt.Key_Right) return;
        if (App.mouse) return;
        const to = current + (e.key === Qt.Key_Left ? -1 : 1);
        // At the end of a row a key held down stays there.
        e.accepted = true;
        if (to >= 0 && to < count) go(to, false);
    }

    // The same spring the cards open on, so the row and the card move as one.
    Spring { id: slide; response: App.reduced ? 0.09 : 0.4; damping: 1; near: 0.05 }
    onRestChanged: Qt.callLater(fit)
    onRoomChanged: Qt.callLater(fit)
    onPitchChanged: Qt.callLater(fit)
    // The places have changed size, or there are more or fewer of them.
    function fit() {
        const at = Math.round(slide.to / pitch) * pitch;
        slide.to = openIndex >= 0 ? at : Math.max(0, Math.min(Math.max(0, rest - room), at));
        if (openIndex >= 0) show(openIndex);
    }

    Words {
        id: heading
        visible: shelf.title !== ""
        x: Theme.safeX
        y: App.reduced ? 0 : 30 * shelf.side * shelf.veil(0)
        opacity: { const q = Math.max(0, Math.min(1, (shelf.fold.x - shelf.headHeight + 60) / 60)); return shelf.there(0) * q * q * (3 - 2 * q); }
        text: shelf.title
        size: Theme.shelf
        Accessible.role: Accessible.Heading
    }

    Item {
        id: row
        y: shelf.headHeight
        x: Theme.safeX - slide.value
        width: shelf.rest
        height: shelf.posterHeight

        Repeater {
            id: cards
            model: Places { count: shelf.count }
            // They can be made in any order, so each is joined to its neighbours as it comes.
            onItemAdded: (i, item) => {
                item.before = i > 0 ? itemAt(i - 1) : null;
                const next = itemAt(i + 1);
                if (next) next.before = item;
            }
            Item {
                id: slot
                required property int index
                property Item before: null
                readonly property var game: { shelf.revision; return shelf.games.at(shelf.first + index); }
                readonly property alias card: loader.item
                readonly property bool near: index >= shelf.from && index <= shelf.till
                readonly property real about: near ? Theme.safeX + index * shelf.pitch - slide.value : 1e5
                x: before ? before.x + before.width + shelf.gap : index * shelf.pitch
                // The card sinks by 30 of its own; the rest is here, and up where it goes that way.
                readonly property real veiled: card && !shelf.still ? shelf.veil(about) : 0
                y: veiled > 0 && !App.reduced ? (54 * shelf.side - 30) * card.dim : 0
                width: card ? card.width : shelf.posterWidth
                height: shelf.posterHeight
                z: card ? card.z : 0
                // How far out over either safe edge it is.
                readonly property real out: near ? Math.max(x + width - slide.value - shelf.room, slide.value - x) / width : 1
                opacity: Math.max(0, Math.min(1, 1 - 1.5 * (out - 0.02)))
                Loader {
                    id: loader
                    // Only what is on screen or about to be.
                    active: slot.near || early || shelf.openIndex === slot.index || shelf.current === slot.index
                    readonly property bool early: slot.index > shelf.till && slot.index <= shelf.ahead
                    asynchronous: early // no other, or a new row would be there before its cards
                    sourceComponent: Card {
                        game: slot.game
                        source: shelf.place + "|" + slot.game.id
                        posterWidth: shelf.posterWidth
                        posterHeight: shelf.posterHeight
                        index: slot.index
                        shelfHeld: shelf.heldIndex
                        away: slot.out > 0.6
                        row: shelf
                        place: slot
                        veil: slot.veiled
                        there: slot.veiled > 0 ? shelf.there(slot.about) : 1
                        activeFocusOnTab: false
                        onOpened: {
                            shelf.openIndex = slot.index;
                            shelf.current = slot.index;
                            shelf.show(slot.index);
                            if (App.mouse) Nav.column = shelf.leftOf(slot.index);
                        }
                        onClosed: if (shelf.openIndex === slot.index) { shelf.openIndex = -1; if (App.mouse) shelf.settle(); }
                    }
                }
            }
        }
    }

    // ---- With a mouse ----

    HoverHandler {
        id: over
        property bool fresh: true
        onHoveredChanged: if (!hovered) fresh = true
        onPointChanged: {
            if (!hovered || App.reduced) return;
            const p = point.position;
            if (fresh) { fresh = false; ex.snap(p.x); ey.snap(p.y); }
            else { ex.to = p.x; ey.to = p.y; }
        }
    }
    WheelHandler {
        orientation: Qt.Horizontal
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: e => shelf.push(e)
    }
    WheelHandler {
        acceptedModifiers: Qt.ShiftModifier
        acceptedDevices: PointerDevice.Mouse
        onWheel: e => shelf.push(e)
    }
    function push(e) {
        const end = Math.max(0, rest - room);
        const d = e.angleDelta.x || e.angleDelta.y;
        if (e.pixelDelta.x !== 0) { slide.follow(-e.pixelDelta.x / Theme.unit, end); gather.restart(); }
        else if (d) { slide.wheel(-d / 120, pitch, end); gather.restart(); }
    }

    // Let go between two places, it goes on to the nearer one.
    Timer { id: gather; interval: 160; onTriggered: slide.wheel(0, shelf.pitch, Math.max(0, shelf.rest - shelf.room), shelf.pitch) }

    component Turner: Press {
        id: turner
        property string icon
        property bool wanted: false
        width: 56
        height: 96
        activeFocusOnTab: false
        followsPointer: false
        y: shelf.headHeight + (shelf.posterHeight - height) / 2
        z: 5
        enabled: wanted
        opacity: wanted && over.hovered && App.mouse ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
        Rectangle { anchors.fill: parent; radius: width / 2; color: turner.hovered ? "#33ffffff" : "#14ffffff"; Behavior on color { ColorAnimation { duration: 110 } } }
        Icon { anchors.centerIn: parent; name: turner.icon; size: 32; color: Theme.primary }
    }
    Turner { icon: "caret-left"; label: "Back"; x: 4; wanted: shelf.canTurnBack; onClicked: shelf.turn(-1) }
    Turner { icon: "caret-right"; label: "More"; x: shelf.width - width - 4; wanted: shelf.canTurnOn; onClicked: shelf.turn(1) }
}
