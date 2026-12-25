import QtQuick
import Kumori

// A row of cards. The cards beside the open one make room for it, and the row slides so that one
// always opens fully inside the safe edge.
Item {
    id: shelf

    property string title
    property var games          // a GameList
    property int first: 0
    property int most: 1000
    property string place       // names its tiles
    property Page page

    readonly property int columns: Math.max(5, Math.round((width - 2 * Theme.safeX + gap) / 256))
    readonly property real gap: 36
    readonly property real posterWidth: Math.floor((width - 2 * Theme.safeX - gap * (columns - 1)) / columns)
    readonly property real posterHeight: Math.round(posterWidth * 1.5)
    readonly property real openWidth: Math.round(posterHeight * 16 / 9)
    readonly property real pitch: posterWidth + gap
    readonly property int count: { games.count; return Math.max(0, Math.min(most, games.count - first)); }
    readonly property real headHeight: title ? heading.height + Theme.group : Theme.medium
    readonly property real rest: count * pitch - gap
    readonly property real room: width - 2 * Theme.safeX
    property int openIndex: -1
    property int current: 0
    property int revision: 0
    readonly property int heldIndex: {
        const m = Nav.motion;
        if (!m || !m.artVisible || m.source.indexOf(place + "|") !== 0) return -1;
        for (let i = 0; i < count; ++i) if (place + "|" + games.at(first + i).id === m.source) return i;
        return -1;
    }

    activeFocusOnTab: count > 0
    implicitHeight: headHeight + posterHeight + Theme.clearance
    height: implicitHeight
    Accessible.role: Accessible.List
    Accessible.name: title

    Connections {
        target: shelf.games
        function onModelReset() { shelf.revision++; shelf.openIndex = -1; shelf.current = Math.min(shelf.current, Math.max(0, shelf.count - 1)); }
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
    // Slides just far enough for card `i` to open inside the safe edges.
    function show(i) {
        const left = i * pitch;
        const end = Math.max(0, rest + openWidth - posterWidth - room);
        let to = slide.to;
        if (left < to) to = left;
        if (left + openWidth > to + room) to = left + openWidth - room;
        slide.to = Math.max(0, Math.min(end, to));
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
    Spring { id: slide; response: App.reduced ? 0.09 : 0.46; damping: 1; near: 0.05 }
    onRestChanged: Qt.callLater(settle)

    Words {
        id: heading
        visible: shelf.title !== ""
        x: Theme.safeX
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
            model: shelf.count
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
                readonly property real about: Theme.safeX + index * shelf.pitch - slide.value
                x: before ? before.x + before.width + shelf.gap : index * shelf.pitch
                width: card ? card.width : shelf.posterWidth
                height: shelf.posterHeight
                z: card ? card.z : 0
                Loader {
                    id: loader
                    // Only what is on screen or about to be.
                    active: slot.about < shelf.width + shelf.openWidth && slot.about + shelf.pitch > -shelf.openWidth || shelf.openIndex === slot.index || shelf.current === slot.index
                    sourceComponent: Card {
                        game: slot.game
                        source: shelf.place + "|" + slot.game.id
                        posterWidth: shelf.posterWidth
                        posterHeight: shelf.posterHeight
                        openWidth: shelf.openWidth
                        index: slot.index
                        shelfHeld: shelf.heldIndex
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

    HoverHandler { id: over }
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
        if (e.pixelDelta.x !== 0) slide.snap(Math.max(0, Math.min(end, slide.value - e.pixelDelta.x / Theme.unit)));
        else slide.to = Math.max(0, Math.min(end, slide.to - d / 120 * pitch));
    }

    component Turner: Press {
        id: turner
        property string icon
        property bool wanted: false
        width: 60
        height: 96
        activeFocusOnTab: false
        followsPointer: false
        y: shelf.headHeight + (shelf.posterHeight - height) / 2
        z: 5
        enabled: wanted
        opacity: wanted && over.hovered && App.mouse ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 140 } }
        Rectangle { anchors.fill: parent; radius: Theme.buttonRadius; color: turner.hovered ? "#fafafa" : "#d9161616"; Behavior on color { ColorAnimation { duration: 110 } } }
        Icon { anchors.centerIn: parent; name: turner.icon; size: 32; color: turner.hovered ? Theme.ink : Theme.primary }
    }
    Turner { icon: "caret-left"; label: "Back"; x: 10; wanted: shelf.canTurnBack; onClicked: shelf.turn(-1) }
    Turner { icon: "caret-right"; label: "More"; x: shelf.width - width - 10; wanted: shelf.canTurnOn; onClicked: shelf.turn(1) }
}
