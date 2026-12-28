import QtQuick
import QtQuick.Effects
import Kumori

// The choices for one row, on glass that runs out of the row's edge like a drop and back into it:
// beside the panel the row is in, or under or over a row in Settings. It never lies on the row
// itself, and closes with the choice. Where several can be chosen it stays for the next.
FocusScope {
    id: pick
    property Item row               // where it opens
    property var options: []        // value, text, note, can
    property var read
    property var write
    property Item page: Nav.page    // what its glass looks through
    property real edge: -1          // of the panel it opens beside, if there is one
    readonly property bool aside: edge >= 0
    readonly property var value: read ? read() : null
    property bool several: false    // `value` is a list, and `write` turns one of them on or off
    readonly property int chosen: options.findIndex(o => has(o.value))
    function has(v) { return several ? value.includes(v) : v === value; }
    readonly property bool pill: row instanceof Action // which has its words on the left, and round ends
    property int start: 0           // the one it opened on
    readonly property real each: 58
    property rect from: Qt.rect(0, 0, 0, 0)
    property bool done: true
    property bool came: false       // its springs also speak up while it is being made
    readonly property real spread: aside ? Math.max(0, drop.shape.x + drop.shape.z) : 0 // how far past that edge it reaches
    signal closed()
    anchors.fill: parent

    function measure() {
        const at = row.mapToItem(pick, 0, 0);
        from = Qt.rect(at.x, at.y, row.width, row.height);
    }
    onEdgeChanged: if (row) measure()
    onWidthChanged: if (row) measure()
    onHeightChanged: if (row) measure()
    Component.onCompleted: { out.snap(0); grow.snap(0); come(); }
    Component.onDestruction: Nav.pop(pick)
    // Also on its way back into the row.
    function come() {
        if (!done) return;
        measure();
        came = true;
        done = false;
        Nav.push(pick);
        start = Math.max(0, chosen);
        const one = rows.itemAt(start);
        if (one) { list.jump(one.y - (list.height - one.height) / 2); list.first = scroll.to; one.forceActiveFocus(Qt.OtherFocusReason); }
    }
    // The row has the keys again at once, while the glass is still going.
    function leave() {
        if (done) return;
        done = true;
        Nav.pop(pick);
    }
    function take(o) {
        if (done || o.can === false) return;
        write(o.value);
        if (!several) leave();
    }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()
    Keys.onPressed: e => {
        if (e.key === Qt.Key_Left) { leave(); e.accepted = true; }
        else if (e.key === Qt.Key_Right) e.accepted = true;
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
            e.accepted = true;
            moveBy(e.key === Qt.Key_Up ? -1 : 1);
        }
    }
    function moveBy(by) {
        let i = -1;
        for (let k = 0; k < rows.count; ++k) if (rows.itemAt(k).activeFocus) i = k;
        for (i += by; i >= 0 && i < rows.count; i += by) if (rows.itemAt(i).can) { rows.itemAt(i).forceActiveFocus(Qt.OtherFocusReason); list.reveal(rows.itemAt(i)); return; }
    }
    Connections {
        target: App
        enabled: Nav.scope === pick && !pick.done
        property real travel: 0
        function onScrolled(dy) {
            if (dy * travel < 0) travel = 0;
            travel += dy;
            if (Math.abs(travel) >= 12) { pick.moveBy(Math.sign(travel)); travel = 0; }
        }
    }

    // Away from the edge first, then to its full size along it.
    Spring { id: out; to: pick.done ? 0 : 1; response: App.reduced ? 0.09 : pick.done ? 0.26 : 0.36; damping: pick.done ? 1 : 0.8; onValueChanged: if (pick.came && pick.done && value < 0.02) pick.closed(); onMovingChanged: if (pick.came && pick.done && !moving) pick.closed() }
    Spring { id: grow; to: pick.done ? 0 : 1; response: App.reduced ? 0.09 : pick.done ? 0.24 : 0.46; damping: pick.done ? 1 : 0.8 }

    Shield { enabled: !pick.done; onOutside: pick.leave() }
    TapHandler { enabled: !pick.done; acceptedButtons: Qt.BackButton; onTapped: pick.leave() }

    // The row it belongs to stays lit.
    Rectangle {
        readonly property real inset: pick.aside || pick.pill ? 0 : 6
        x: pick.from.x + inset; y: pick.from.y + inset
        width: pick.from.width - 2 * inset; height: pick.from.height - 2 * inset
        radius: pick.pill ? height / 2 : pick.aside ? 32 : 18
        color: "#ffffff"
        opacity: (pick.aside ? 0.13 : 0.085) * Math.max(0, Math.min(1, out.value))
    }

    Behind { id: behind; page: pick.page; area: Qt.rect(drop.x - 24, drop.y - 24, drop.width + 48, drop.height + 48) }

    RectangularShadow {
        visible: !pick.aside // over a game it would be drawn again for every picture
        x: drop.x + drop.shape.x; y: drop.y + drop.shape.y; width: drop.shape.z; height: drop.shape.w
        radius: 30; blur: 50; offset.y: 14
        color: Qt.rgba(0, 0, 0, 0.5 * Math.max(0, Math.min(1, out.value)))
    }

    // Where it may be drawn: from the edge it comes out of to a little past where it ends up.
    Item {
        id: drop
        readonly property real spare: 24
        readonly property real gap: pick.aside ? 12 : 6
        readonly property real under: pick.height - 40 - pick.from.y - pick.from.height - gap
        readonly property real above: pick.from.y - gap - 120 // clear of the tabs
        readonly property real full: pick.options.length * pick.each + 20
        readonly property bool down: full <= under || under >= above
        readonly property real wide: Math.max(300, Math.min(widest.width + 112, pick.aside ? pick.width - pick.edge - gap - 40 : pick.width - 2 * Theme.medium))
        readonly property real tall: Math.min(full, pick.aside ? pick.height - 80 : Math.max(3 * pick.each, down ? under : above))
        readonly property rect home: {
            if (pick.aside) {
                // The one in use level with the row.
                const level = pick.from.y + pick.from.height / 2 - 10 - pick.each / 2 - (pick.start * pick.each - list.first);
                return Qt.rect(Math.round(pick.edge + gap), Math.round(Math.max(40, Math.min(pick.height - tall - 40, level))), wide, tall);
            }
            return Qt.rect(Math.round(pick.pill ? Math.min(pick.from.x, pick.width - wide - Theme.medium) : Math.max(Theme.medium, pick.from.x + pick.from.width - wide - 10)),
                Math.round(down ? pick.from.y + pick.from.height + gap : pick.from.y - gap - tall), wide, tall);
        }
        x: pick.aside ? pick.edge : home.x - spare
        y: pick.aside || !down ? home.y - spare : pick.from.y + pick.from.height
        width: pick.aside ? home.x + home.width + spare - x : home.width + 2 * spare
        height: pick.aside ? home.height + 2 * spare : down ? home.y + home.height + spare - y : pick.from.y - y
        clip: out.moving || grow.moving
        opacity: App.reduced ? Math.max(0, Math.min(1, out.value)) : 1

        function between(a, b, t) { return a + (b - a) * t; }
        // It starts just out of sight behind the edge.
        readonly property vector4d seed: pick.aside ? Qt.vector4d(-70, pick.from.y + pick.from.height / 2 - y - 28, 60, 56)
            : Qt.vector4d(pick.pill ? spare : width - spare - 220, down ? -60 : height + 10, pick.pill ? pick.from.width : 220, 50)
        readonly property vector4d shape: {
            const a = seed, bx = home.x - x, by = home.y - y;
            if (App.reduced) return Qt.vector4d(bx, by, home.width, home.height);
            const h = pick.aside ? out.value : grow.value, v = pick.aside ? grow.value : out.value;
            return Qt.vector4d(between(a.x, bx, h), between(a.y, by, v), Math.max(1, between(a.z, home.width, h)), Math.max(1, between(a.w, home.height, v)));
        }
        // What it hangs from on the way, most of all half way out.
        readonly property real neck: App.reduced ? 0 : Math.max(0, 4 * out.value * (1 - out.value))
        readonly property vector4d root: neck <= 0 ? Qt.vector4d(0, 0, 0, 0)
            : pick.aside ? Qt.vector4d(-60, seed.y - 6, 50 + 16 * neck, 68)
            : down ? Qt.vector4d(seed.x, -60, seed.z, 50 + 16 * neck) : Qt.vector4d(seed.x, height + 10 - 16 * neck, seed.z, 60)

        Glass {
            anchors.fill: parent
            // In Settings there are only words to bend, and those read as a mistake upside down in its
            // edge. There it shows no more than their light.
            under: pick.aside ? behind.clear : behind.frost
            over: pick.aside ? behind.frost : null
            liquid: true
            shade: under ? "#0e0e10" : "#262628"
            tint: under ? 0.4 : 0.98
            lift: under && !pick.aside ? 0.06 : 0 // Settings is nearly black under it
            most: 0.3
            rim: pick.aside ? 1.2 : 0.9
            reach: pick.aside ? 30 : 16
            radius: 30
            corners: Qt.point(30, 30)
            shapeA: drop.shape
            shapeB: drop.root
            melt: Qt.point(56 * drop.neck, 0)
        }
        MouseArea { anchors.fill: panel; enabled: !pick.done; acceptedButtons: Qt.AllButtons } // a press between its rows is not one outside it

        Item {
            id: panel
            x: drop.shape.x; y: drop.shape.y
            width: drop.shape.z; height: drop.shape.w
            clip: drop.clip
            opacity: Math.max(0, Math.min(1, out.value * 1.8 - 0.7))

            // As wide as its longest line.
            Column {
                id: widest
                visible: false
                Repeater {
                    model: pick.options.length
                    Row {
                        required property int index
                        spacing: 28
                        Words { text: pick.options[parent.index].text; size: Theme.caption + 1; weight: Font.Medium }
                        Words { text: pick.options[parent.index].note ?? ""; size: Theme.detail - 1 }
                    }
                }
            }

            Item {
                id: list
                // Along the edge its words stay where they are while the glass opens around them.
                x: 10 + (pick.aside ? 0 : drop.home.x - drop.x - panel.x)
                y: 10 + (pick.aside ? drop.home.y - drop.y - panel.y : drop.down ? 0 : panel.height - drop.tall)
                width: drop.wide - 20
                height: drop.tall - 20
                clip: rest > 0
                readonly property real rest: Math.max(0, column.height - height)
                onRestChanged: {
                    if (!pick.came) return;
                    const to = Math.max(0, Math.min(rest, scroll.to));
                    if (scroll.value < 0 || scroll.value > rest) jump(scroll.value);
                    scroll.to = to;
                    const item = Window.activeFocusItem;
                    if (item && item.parent === column) reveal(item);
                }
                property real first: 0  // how far it was scrolled as it opened
                function jump(y) { scroll.snap(Math.max(0, Math.min(rest, y))); }
                function reveal(item) {
                    if (item.y < scroll.to) scroll.to = item.y;
                    else if (item.y + item.height > scroll.to + height) scroll.to = Math.min(rest, item.y + item.height - height);
                }
                Spring { id: scroll; response: App.reduced ? 0.09 : 0.3; damping: 1; bounded: true; near: 0.05 }
                WheelHandler {
                    enabled: list.rest > 0
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: e => {
                        if (e.pixelDelta.y !== 0) list.jump(scroll.value - e.pixelDelta.y / Theme.unit);
                        else scroll.wheel(-e.angleDelta.y / 120, 2 * pick.each, list.rest);
                    }
                }
                Item {
                    y: -Math.round(scroll.value)
                    width: parent.width
                    height: column.height
                    Column {
                        id: column
                        width: parent.width
                        Repeater {
                            id: rows
                            model: pick.options.length
                            Press {
                                id: one
                                required property int index
                                readonly property var option: pick.options[index]
                                readonly property bool can: option.can !== false
                                readonly property bool checked: pick.has(option.value)
                                readonly property bool glides: true
                                width: column.width
                                height: pick.each
                                enabled: can && !pick.done
                                opacity: can ? 1 : 0.4
                                label: option.text + (option.note ? ", " + option.note : "")
                                Accessible.role: pick.several ? Accessible.CheckBox : Accessible.RadioButton
                                Accessible.checked: checked
                                onClicked: pick.take(option)
                                Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; name: "check"; size: 24; opacity: one.checked ? 1 : 0; scale: one.checked || App.reduced ? 1 : 0.6; Behavior on opacity { NumberAnimation { duration: 90 } } Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutBack } } }
                                Words { x: 56; width: Math.min(implicitWidth, one.width - x - 22 - (note.text ? note.implicitWidth + 20 : 0)); anchors.verticalCenter: parent.verticalCenter; text: one.option.text; size: Theme.caption + 1; weight: Font.Medium; font.features: ({ "tnum": 1 }) }
                                Words { id: note; anchors.right: parent.right; anchors.rightMargin: 22; anchors.verticalCenter: parent.verticalCenter; text: one.option.note ?? ""; size: Theme.detail - 1; color: Theme.secondary; font.features: ({ "tnum": 1 }) }
                            }
                        }
                    }
                    Glide { carried: scroll.moving && Math.abs(scroll.speed) > 140; inset: 0; radius: 20; strength: 0.13 }
                }
            }
        }
    }
}
