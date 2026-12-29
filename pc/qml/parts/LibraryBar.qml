import QtQuick
import Kumori

// The top of the library: its name, how many games, and level with them two small pieces of glass.
// Each stretches into its choices and draws back again: Filter to the right, the order, at the other
// end, to the left. Closed, they say what is on. Nothing else on the page moves for it.
FocusScope {
    id: bar
    property string title
    property int all: 0            // games there are, and of them on show
    property int shown: 0
    property var filters
    property var orders: []        // value, text
    property string order
    property real scrolled: 0      // how far its page is, for what shows through the glass
    signal ordered(string by)
    signal taken()                 // the keys have come to it
    width: parent.width
    height: 64
    onActiveFocusChanged: if (activeFocus) taken()
    // To the keys it is one row, or Up from a tile between its two ends would pass it by.
    activeFocusOnTab: true
    function landFrom(from, key) {
        const middle = bar.mapToItem(null, bar.width / 2, 0).x;
        (sort.visible && from > middle || !filter.visible ? sort : filter).head.forceActiveFocus(Qt.OtherFocusReason);
        return true;
    }
    Keys.onLeftPressed: App.move(bar, Qt.Key_Left)
    Keys.onRightPressed: App.move(bar, Qt.Key_Right)
    function first() { (filter.visible ? filter : sort).head.forceActiveFocus(Qt.OtherFocusReason); }

    // ---- Which are open ----
    // Where there is no room for both, the one opened last stays, and the other one is back as soon
    // as the window has room again.
    property bool filtering: false
    property bool sorting: false
    property bool sortLast: false
    readonly property real room: width - Theme.safeX - filter.x - 24
    readonly property bool both: filter.full + sort.full <= room
    function press(pane) {
        const open = !pane.out, sorts = pane === sort;
        if (pane === filter) picks.settle();
        if (open) sortLast = sorts;
        if (sorts || open && !both) sorting = sorts && open;
        if (!sorts || open && !both) filtering = !sorts && open;
    }
    Keys.onEscapePressed: e => fold(e)
    Keys.onBackPressed: e => fold(e)
    function fold(e) {
        const pane = filter.out && filter.activeFocus ? filter : sort.out && sort.activeFocus ? sort : null;
        e.accepted = !!pane;
        if (!pane) return;
        pane.head.forceActiveFocus(Qt.OtherFocusReason); // first, or they would still be on a choice that goes
        press(pane);
    }

    // ---- What is on, in words ----
    function named(none, several, on, choices) {
        if (on.length === 0) return none;
        return on.length === 1 ? choices.find(c => c.value === on[0])?.text ?? none : on.length + " " + several;
    }
    readonly property string told: {
        const f = filters, on = [];
        if (f.free) on.push("Free to Play");
        if (f.favorite) on.push("Favorites");
        if (f.unplayed) on.push("Not Played Yet");
        if (f.stores.length) on.push(named("", "stores", f.stores, f.storeChoices));
        if (f.genres.length) on.push(named("", "genres", f.genres, f.genreChoices));
        return on.length > 3 ? on.slice(0, 2).join(", ") + " and " + (on.length - 2) + " more" : on.join(", ");
    }

    // The keys or a press in one of them make it the one that stays.
    Connections { target: filter; function onActiveFocusChanged() { if (filter.activeFocus) bar.sortLast = false; } }
    Connections { target: sort; function onActiveFocusChanged() { if (sort.activeFocus) bar.sortLast = true; } }

    Words {
        id: name
        x: Theme.safeX
        // The middle of its capitals on the middle of the glass.
        y: Math.round(bar.height / 2 + 0.364 * size - baselineOffset)
        text: bar.title
        size: Theme.heading
        Accessible.role: Accessible.Heading
    }
    Words {
        id: number
        readonly property var say: n => n.toLocaleString(Qt.locale(), "f", 0)
        x: name.x + name.width + Theme.medium
        anchors.baseline: name.baseline
        text: bar.filters.any ? say(bar.shown) + " of " + say(bar.all) : say(bar.all) + (bar.all === 1 ? " game" : " games")
        size: Theme.callout - 2
        color: Theme.tertiary
        font.features: ({ "tnum": 1 })
        // A new number comes up into its place.
        onTextChanged: if (made && !App.reduced) { fresh.snap(0); fresh.to = 1; }
        property bool made: false
        Component.onCompleted: made = true
        Spring { id: fresh; to: 1; response: 0.42; damping: 0.7 }
        opacity: Math.max(0, Math.min(1, 0.2 + 0.8 * fresh.value))
        transform: Translate { y: 12 * (1 - fresh.value) }
    }
    // As much room as either of them ever takes, so that Filter stays where it is.
    TextMetrics { id: most; font: number.font; text: number.say(bar.all) + " of " + number.say(bar.all) }
    TextMetrics { id: plain; font: number.font; text: number.say(bar.all) + " games" }

    Pane {
        id: filter
        x: Math.ceil(number.x + Math.max(most.advanceWidth, plain.advanceWidth)) + 36
        visible: list.width > 0
        out: bar.filtering && (bar.both || !bar.sorting || !bar.sortLast)
        head: mark
        grip: mark.wide
        rests: mark.wide + (bar.told ? summary.width + 8 : 4)
        // Up to three that are on go along into the closed glass, and their light patches become one.
        kept: {
            if (App.reduced) return [];
            const on = [];
            for (const o of options.children) if (o.selected === true && o.visible) on.push(o);
            return on.length > 3 ? [] : on;
        }
        slots: {
            const at = [];
            let x = summary.x + 20;
            for (const o of kept) { at.push(x); x += o.word + comma.advanceWidth; }
            return at;
        }
        pill: Qt.rect(summary.x, summary.y, summary.width, summary.height)
        inner: list.x
        TextMetrics { id: comma; font: tells.font; text: ", " }
        full: list.x + list.width + 6

        Press {
            id: mark
            readonly property real wide: 72 + Math.ceil(says.implicitWidth) + 22
            width: filter.out ? wide : filter.width
            height: 64
            landing: true
            label: "Filter" + (bar.told ? ", " + bar.told : "")
            Accessible.description: filter.out ? "Open" : ""
            onClicked: bar.press(filter)
            Icon { x: 26; anchors.verticalCenter: parent.verticalCenter; name: "sliders-horizontal"; size: 30 }
            Words { id: says; x: 72; anchors.verticalCenter: parent.verticalCenter; text: "Filter"; size: Theme.caption; weight: Font.DemiBold }
        }
        // Closed, what is on lies in the same light patch as when it is open. This one only shows where
        // they do not go there themselves.
        Rectangle {
            id: summary
            x: mark.wide
            y: 8
            width: Math.min(560, Math.ceil(tells.implicitWidth) + 40)
            height: 48
            radius: 24
            color: "#2effffff"
            opacity: bar.told && filter.kept.length === 0 ? filter.shut : 0
            visible: opacity > 0.004
            Words { id: tells; x: 20; width: Math.min(implicitWidth, parent.width - 40); anchors.verticalCenter: parent.verticalCenter; text: bar.told; size: Theme.caption; weight: Font.DemiBold }
        }
        Item {
            id: list
            x: mark.wide - 6
            y: 6
            width: options.width
            height: 52
            enabled: filter.out
            Row {
                id: options
                spacing: 4
                Option { pane: filter; visible: bar.filters.anyFree; text: "Free to Play"; selected: bar.filters.free; onClicked: bar.filters.toggle("free") }
                Option { pane: filter; visible: bar.filters.anyFavorite; text: "Favorites"; selected: bar.filters.favorite; onClicked: bar.filters.toggle("favorite") }
                Option { pane: filter; visible: bar.filters.anyUnplayed; text: "Not Played Yet"; selected: bar.filters.unplayed; onClicked: bar.filters.toggle("unplayed") }
                Option {
                    id: stores
                    pane: filter
                    visible: bar.filters.storeChoices.length > 1
                    opens: true
                    text: bar.named("Store", "stores", bar.filters.stores, bar.filters.storeChoices)
                    selected: bar.filters.stores.length > 0
                    onClicked: picks.choose(stores, bar.filters.storeChoices, () => bar.filters.stores, v => bar.filters.toggleStore(v))
                }
                Option {
                    id: genres
                    pane: filter
                    visible: bar.filters.genreChoices.length > 1
                    opens: true
                    text: bar.named("Genre", "genres", bar.filters.genres, bar.filters.genreChoices)
                    selected: bar.filters.genres.length > 0
                    onClicked: picks.choose(genres, bar.filters.genreChoices, () => bar.filters.genres, v => bar.filters.toggleGenre(v))
                }
                Option { pane: filter; visible: bar.filters.any; label: "Clear Filters"; icon: "x"; onClicked: { bar.first(); bar.filters.clear(); } }
            }
            Glide { on: filter.out; opacity: filter.there(list.x + shape.x + shape.width) * Math.max(0, Math.min(1, (filter.way - 0.75) / 0.25)); inset: 0; radius: 26; strength: 0.1; past: 12 } // never outside the glass, nor where one that stays has left
        }
    }
    Picks { id: picks }

    Pane {
        id: sort
        x: bar.width - Theme.safeX - width
        out: bar.sorting && (bar.both || !bar.filtering || bar.sortLast)
        head: turn
        backwards: true
        grip: turn.wide
        rests: 26 + chosen + 14 + turn.wide - 14
        full: turn.wide + cells.width + 6
        readonly property int index: Math.max(0, bar.orders.findIndex(o => o.value === bar.order))
        property real one: 40
        property real chosen: 0
        // Where the middle of the word in use is on its way.
        readonly property real middle: (index + 0.5) * one + (cells.width - chosen / 2 - (index + 0.5) * one) * (1 - way)

        Press {
            id: turn
            readonly property real wide: 66
            x: sort.width - width
            width: sort.out ? wide : sort.width
            height: 64
            label: "Sort, " + (bar.orders[sort.index]?.text ?? "")
            Accessible.description: sort.out ? "Open" : ""
            onClicked: bar.press(sort)
            Icon { x: parent.width - 24 - size; anchors.verticalCenter: parent.verticalCenter; name: "caret-up-down"; size: 28 }
        }
        Item {
            id: cells
            x: sort.width - turn.wide - width
            width: bar.orders.length * sort.one
            height: 64
            // The mark of the one in use goes along with its word.
            Item {
                x: chosenOne ? Math.max(chosenOne.moved, sort.full - long - sort.index * sort.one) : 0 // and never past the end of the glass
                readonly property real long: sort.width
                width: parent.width
                height: parent.height
                readonly property Item chosenOne: cellRows.made > sort.index ? cellRows.itemAt(sort.index) : null
                opacity: Math.max(0, Math.min(1, 1.6 * sort.way - 0.4))
                Lens {
                    inset: 6
                    span: Qt.point(sort.index * sort.one, (sort.index + 1) * sort.one)
                    lit: !!parent.chosenOne && parent.chosenOne.lit
                    under: Nav.ground
                }
            }
            Repeater {
                id: cellRows
                property int made: 0 // its count is known before they are there
                onItemAdded: made++
                model: bar.orders.length
                Press {
                    id: cell
                    required property int index
                    readonly property bool on: index === sort.index
                    readonly property real open: (index + 0.5) * sort.one
                    // Closed, the one in use stands beside the mark; the others come up as the glass reaches them.
                    readonly property real rest: cells.width - (words.implicitWidth / 2)
                    readonly property real moved: (rest - open) * (1 - sort.way)
                    x: index * sort.one
                    y: 6
                    width: sort.one
                    height: 52
                    enabled: sort.out
                    activeFocusOnTab: sort.out
                    label: bar.orders[index].text
                    Accessible.role: Accessible.RadioButton
                    Accessible.checked: on
                    onClicked: bar.ordered(bar.orders[index].value)
                    onOnChanged: tell()
                    Component.onCompleted: tell()
                    function tell() { if (on) sort.chosen = Math.ceil(words.implicitWidth); sort.one = Math.max(sort.one, Math.ceil(words.implicitWidth) + 48); }
                    Spring { id: near; to: cell.lit || cell.on ? 1 : 0; response: App.reduced ? 0.09 : 0.22; damping: 1 }
                    Words {
                        id: words
                        x: cell.open + (cell.on ? cell.moved : 0) - cell.x - implicitWidth / 2
                        anchors.verticalCenter: parent.verticalCenter
                        text: cell.label
                        size: Theme.caption
                        weight: Font.DemiBold
                        color: Theme.mix(Theme.secondary, Theme.primary, near.value)
                        // The one in use crosses the others' places on its way, so they come once it is past.
                        readonly property real clear: (Math.abs(sort.middle - cell.open) - (implicitWidth + sort.chosen) / 2 - 4) / 24
                        opacity: cell.on ? 1 : App.reduced ? sort.there(0) : Math.max(0, Math.min(1, (sort.way - 0.6) / 0.3, clear))
                        onImplicitWidthChanged: cell.tell()
                    }
                }
            }
        }
    }

    // A piece of glass that is as long as what it says, or drawn out over its choices.
    component Pane: FocusScope {
        id: pane
        property bool out: false
        property bool backwards: false  // it grows to the left
        property Press head
        property real grip: 64          // how much of it that is, when open
        property var kept: []           // of its choices those that stay to be seen when it is closed,
        property var slots: []          // where the words of each then begin,
        property rect pill              // and the patch they lie in together
        property real inner: 0          // where its choices begin
        property real rests: 64         // its length closed
        property real full: 64          // and open
        readonly property real way: full > rests ? (length - rests) / (full - rests) : 0
        readonly property real shut: Math.max(0, Math.min(1, 1 - 4.4 * open.value)) // once the choices are gone
        // With motion reduced it is there at once, and only its words fade in.
        readonly property real length: App.reduced ? edge.to : edge.value
        // How much is there of what ends this far from its head: all of it once the glass is past.
        function there(far) { return App.reduced ? out ? open.value : 0 : Math.max(0, Math.min(1, (length - far + 26) / 32)) * Math.max(0, Math.min(1, 2.2 * open.value - 0.5)); }
        width: length
        height: 64
        Component.onCompleted: edge.snap(edge.to)
        Spring { id: edge; to: pane.out ? pane.full : pane.rests; response: pane.out ? 0.5 : 0.44; damping: pane.out ? 0.78 : 0.8; near: 0.05 }
        Spring { id: open; to: pane.out ? 1 : 0; response: App.reduced ? 0.09 : pane.out ? 0.38 : 0.3; damping: 1 }
        Spring { id: shine; to: pane.head && pane.head.lit ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.4 : 0.56; damping: 1; near: 0.002 }
        Spring { id: push; to: pane.head && pane.head.pressed ? 1 : 0; response: to ? 0.18 : 0.4; damping: to ? 1 : 0.7; near: 0.002 }
        Gleam { id: gleam; piece: pane.head; radius: 32; lit: !!pane.head && pane.head.lit && !pane.out; varied: true; pressed: !!pane.head && pane.head.pressed }
        // Drawn out quickly it is a little thinner.
        readonly property real thin: App.reduced ? 0 : Math.min(3, Math.abs(edge.speed) * 0.0008) + push.value
        Glass {
            y: pane.thin
            width: pane.width
            height: 64 - 2 * pane.thin
            radius: height / 2
            under: Nav.ground
            nudge: Qt.point(0, -bar.scrolled)
            tint: under ? 0 : 0.8
            soft: 1.2 - 0.5 * shine.value
            lift: 0.09
            most: 0.4
            rim: 1
            glow: shine.value * (1 - 0.65 * Math.min(1, open.value))
            sheen: Qt.vector4d(gleam.amount, gleam.head, gleam.run, gleam.lone)
        }
        // Open, its head is lit like one of the choices.
        Rectangle {
            objectName: "headLight"
            x: pane.backwards ? pane.width - width - 6 : 6
            y: 6
            width: pane.grip - 12
            height: 52
            radius: 26
            color: "#ffffff"
            opacity: 0.12 * shine.value * Math.max(0, Math.min(1, open.value))
            visible: opacity > 0.004
        }
    }
    // One of the choices in it. It never changes its width for being on, so the rest stays still.
    component Option: Press {
        id: option
        property Pane pane
        property string text
        property string icon
        property bool selected: false
        property bool opens: false
        readonly property bool round: true  // for the list that comes out of it
        readonly property bool glides: true
        readonly property real there: pane.there(parent.parent.x + x + width)
        readonly property real word: words.implicitWidth
        readonly property int slot: pane.kept.indexOf(option)
        readonly property bool stays: slot >= 0
        readonly property real gone: stays ? 1 - Math.max(0, Math.min(1, pane.way)) : 0 // how far it is on its way to its slot
        readonly property real shift: stays ? (pane.slots[slot] - pane.inner - x - 24) * gone : 0
        // One that goes waits until those that stay are past its place.
        readonly property real clear: {
            let least = 1;
            if (!stays) for (const o of pane.kept) if (o.x > x) least = Math.min(least, (o.x + 24 + o.shift - x - 24 - word - 20) / 24);
            return Math.max(0, least);
        }
        label: text
        width: icon ? 52 : Math.ceil(words.implicitWidth) + 48 + (opens ? 30 : 0)
        height: 52
        activeFocusOnTab: pane.out
        opacity: stays ? 1 : Math.min(there, clear)
        transform: Translate { x: App.reduced ? 0 : option.stays ? option.shift : -14 * (1 - option.there) }
        Accessible.role: opens ? Accessible.ButtonMenu : icon ? Accessible.Button : Accessible.CheckBox
        Accessible.checked: selected
        Spring { id: on; to: option.selected ? 1 : 0; response: App.reduced ? 0.09 : 0.26; damping: 1 }
        Spring { id: near; to: option.lit || option.marked ? 1 : 0; response: App.reduced ? 0.09 : 0.22; damping: 1 }
        Spring { id: press; to: option.pressed ? 1 : 0; response: to ? 0.16 : 0.34; damping: to ? 1 : 0.7; near: 0.002 }
        readonly property color ink: Theme.mix(Theme.secondary, Theme.primary, Math.max(on.value, near.value))
        Rectangle {
            readonly property real slotX: option.pane.pill.x - option.pane.inner - option.x
            x: 1 + (slotX - 1) * option.gone - option.shift
            y: 1 + (option.pane.pill.y - 7) * option.gone
            width: option.width - 2 + (option.pane.pill.width - option.width + 2) * option.gone
            height: 50 - 2 * option.gone
            radius: height / 2
            color: "#ffffff"
            opacity: 0.18 * on.value * (1 - option.gone + option.gone / Math.max(1, option.pane.kept.length))
        }
        Item {
            anchors.fill: parent
            scale: App.reduced ? 1 : 1 - 0.04 * press.value
            Words { id: words; x: 24; anchors.verticalCenter: parent.verticalCenter; text: option.text; size: Theme.caption; weight: Font.DemiBold; color: option.ink }
            Words { visible: option.stays && option.slot < option.pane.kept.length - 1; anchors.left: words.right; anchors.baseline: words.baseline; text: ","; size: Theme.caption; weight: Font.DemiBold; color: option.ink; opacity: option.gone }
            Icon { visible: option.opens; opacity: Math.max(0, 1 - 2.5 * option.gone); anchors.right: parent.right; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter; name: "caret-down"; size: 22; color: option.ink }
            Icon { visible: option.icon !== ""; anchors.centerIn: parent; name: option.icon; size: 24; color: option.ink }
        }
    }
}
