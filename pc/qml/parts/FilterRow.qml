import QtQuick
import Kumori

// The filters over the search in all of GeForce NOW: one row, of which any number can be on at once. The
// library has its own, in LibraryBar.
FocusScope {
    id: bar
    property var filters
    signal taken()                 // the keys have come to it
    width: parent.width
    height: 64
    onActiveFocusChanged: if (activeFocus) taken()
    function first() { App.enter(chips); }

    Row {
        id: chips
        x: Theme.safeX
        spacing: 12
        Chip { text: "Free to Play"; selected: bar.filters.free; onClicked: bar.filters.toggle("free") }
        Chip { text: "RTX"; selected: bar.filters.rays; onClicked: bar.filters.toggle("rays") }
        Chip { text: "In Library"; selected: bar.filters.owned; onClicked: bar.filters.toggle("owned") }
        Chip {
            id: stores
            visible: bar.filters.storeChoices.length > 1
            opens: true
            text: bar.named("Store", "stores", bar.filters.stores, bar.filters.storeChoices)
            selected: bar.filters.stores.length > 0
            onClicked: picks.choose(stores, bar.filters.storeChoices, () => bar.filters.stores, v => bar.filters.toggleStore(v))
        }
        Chip {
            id: genres
            visible: bar.filters.genreChoices.length > 1
            opens: true
            text: bar.named("Genre", "genres", bar.filters.genres, bar.filters.genreChoices)
            selected: bar.filters.genres.length > 0
            onClicked: picks.choose(genres, bar.filters.genreChoices, () => bar.filters.genres, v => bar.filters.toggleGenre(v))
        }
        Chip { id: clear; visible: bar.filters.any; text: "Clear"; icon: "x"; onClicked: { bar.first(); bar.filters.clear(); } }
    }

    function named(none, several, on, choices) {
        if (on.length === 0) return none;
        return on.length === 1 ? choices.find(c => c.value === on[0])?.text ?? none : on.length + " " + several;
    }
    Picks { id: picks }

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
