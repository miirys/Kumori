import QtQuick
import Kumori

// The filters over a page of games: one row, of which any number can be on at once.
FocusScope {
    id: bar
    property var filters
    property bool catalogue: false // over all of GeForce NOW, and not the library
    default property alias aside: end.data // at the other end of the row
    signal taken()                 // the keys have come to it
    width: parent.width
    height: 64
    onActiveFocusChanged: if (activeFocus) taken()
    function first() { App.enter(chips); }

    Row {
        id: chips
        x: Theme.safeX
        spacing: 12
        Chip { visible: bar.catalogue || bar.filters.anyFree; text: "Free to Play"; selected: bar.filters.free; onClicked: bar.filters.toggle("free") }
        Chip { visible: bar.catalogue; text: "RTX"; selected: bar.filters.rays; onClicked: bar.filters.toggle("rays") }
        Chip { visible: bar.catalogue; text: "In Library"; selected: bar.filters.owned; onClicked: bar.filters.toggle("owned") }
        Chip { visible: !bar.catalogue && bar.filters.anyFavorite; text: "Favorites"; selected: bar.filters.favorite; onClicked: bar.filters.toggle("favorite") }
        Chip { visible: !bar.catalogue && bar.filters.anyUnplayed; text: "Not Played Yet"; selected: bar.filters.unplayed; onClicked: bar.filters.toggle("unplayed") }
        Chip {
            id: stores
            visible: bar.filters.storeChoices.length > 1
            opens: true
            text: bar.named("Store", "stores", bar.filters.stores, bar.filters.storeChoices)
            selected: bar.filters.stores.length > 0
            onClicked: bar.choose(stores, bar.filters.storeChoices, () => bar.filters.stores, v => bar.filters.toggleStore(v))
        }
        Chip {
            id: genres
            visible: bar.filters.genreChoices.length > 1
            opens: true
            text: bar.named("Genre", "genres", bar.filters.genres, bar.filters.genreChoices)
            selected: bar.filters.genres.length > 0
            onClicked: bar.choose(genres, bar.filters.genreChoices, () => bar.filters.genres, v => bar.filters.toggleGenre(v))
        }
        Chip { id: clear; visible: bar.filters.any; text: "Clear"; icon: "x"; onClicked: { bar.first(); bar.filters.clear(); } }
    }
    Row { id: end; anchors.right: parent.right; anchors.rightMargin: Theme.safeX }

    function named(none, several, on, choices) {
        if (on.length === 0) return none;
        return on.length === 1 ? choices.find(c => c.value === on[0])?.text ?? none : on.length + " " + several;
    }
    function choose(row, options, read, write) {
        if (menu.item && !menu.item.done) return;
        menu.active = false;
        menu.ask = { row: row, options: options, read: read, write: write };
        menu.active = true;
    }
    Loader {
        id: menu
        property var ask: null
        parent: Nav.scopeRoot
        anchors.fill: parent
        active: false
        z: 90
        sourceComponent: Pick { several: true; row: menu.ask.row; options: menu.ask.options; read: menu.ask.read; write: menu.ask.write; onClosed: menu.active = false }
    }

    component Chip: Action {
        id: chip
        property bool opens: false
        height: 64
        inset: 28
        textSize: Theme.caption
        centred: false
        readonly property bool ticked: selected && !opens // under the highlight nothing else says so
        implicitWidth: words + (opens || ticked ? 34 : 0)
        Behavior on implicitWidth { enabled: !App.reduced && chip.visible; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        readonly property real words: Math.ceil(text === "" ? 0 : measure.width) + 2 * inset + (icon ? 34 + 16 : 0)
        Accessible.role: opens ? Accessible.ButtonMenu : icon ? Accessible.Button : Accessible.CheckBox
        Accessible.checked: selected
        TextMetrics { id: measure; font.family: "Kumori Text"; font.weight: Font.DemiBold; font.pixelSize: chip.textSize; text: chip.text }
        Icon { visible: chip.opens || chip.ticked; anchors.right: parent.right; anchors.rightMargin: 24; anchors.verticalCenter: parent.verticalCenter; name: chip.opens ? "caret-down" : "check"; size: 22; color: chip.ink }
    }
}
