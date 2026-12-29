import QtQuick
import QtQuick.Effects
import Kumori

// The choices for one row, on glass that runs out of what was pressed like a drop and back into it:
// beside the panel the row is in, or under or over a button or a row in Settings. It closes with the
// choice. Where several can be chosen it stays for the next.
//
// The words of what was pressed lie over the glass.
// - Out of a button it is a drop, and in Settings it runs down from the value. On the way back both
//   gather towards the middle of what they came from. The choices are gone before the glass is near it,
//   so that no words ever lie on others: what arrives is only a drop. It runs up into its button, which
//   gives with it and swings out; behind a value it is gone as it gets there.
// - Beside a panel its way back is its way out turned round. It is as narrow as what it came from before
//   it is back at it, and its near edge stays clear of that until then.
// - The value that was chosen comes into focus in place of the old one just as far as the glass is back
//   (`turned`): one motion, and not two in one spot.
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
    readonly property bool pill: row instanceof Action || row?.round === true // which has its words on the left, and round ends
    readonly property bool drips: pill && !aside && !App.reduced
    property int start: 0           // the one it opened on
    readonly property real each: 58
    property rect from: Qt.rect(0, 0, 0, 0)
    property bool done: true
    property bool came: false       // its springs also speak up while it is being made
    property bool settled: false    // out as far as it goes, more or less. Until then its rows only pass under the pointer.
    readonly property real spread: aside ? Math.max(0, drop.shape.x + drop.shape.z) : 0 // how far past that edge it reaches
    readonly property bool back: done && out.value < 0.3 // only the end of its way is left
    property bool taking: false
    property real turned: 1         // how far the value it belongs to has become the new one, as the glass gets back to it
    readonly property Item lifted: row instanceof Entry && !aside && !App.reduced && row.enabled ? lent : null
    signal closed()
    anchors.fill: parent

    function measure() {
        const at = row.mapToItem(pick, 0, 0);
        const to = row.mapToItem(pick, row.width, row.height); // it may be lifted
        from = Qt.rect(at.x, at.y, to.x - at.x, to.y - at.y);
        if (!(row instanceof Entry)) return;
        const middle = row.middle, words = middle.mapToItem(pick, 0, 0);
        lent.x = words.x; lent.y = words.y;
        lent.width = middle.width; lent.height = middle.height;
        lent.scale = from.width / row.width; // it gives a little when it is pressed
    }
    // A button grows with what it says, and the page may be scrolled on while the glass goes back.
    Connections { target: pick.pill ? pick.row : null; function onWidthChanged() { pick.measure(); } function onXChanged() { pick.measure(); } function onScaleChanged() { pick.measure(); } }
    onEdgeChanged: if (row) measure()
    onWidthChanged: if (row) measure()
    onHeightChanged: if (row) measure()
    Component.onCompleted: { out.snap(0); grow.snap(0); glassy.snap(0); shut.snap(0); come(); }
    Component.onDestruction: {
        Nav.pop(pick);
        if (row instanceof Entry && row.list === pick) row.list = null;
    }
    // Also on its way back into the row.
    function come() {
        if (!done) return;
        if (drips) give.push(-0.7); // it draws in a little as it lets go of the drop
        measure();
        came = true;
        if (row instanceof Entry) row.list = pick;
        settled = false;
        if (turned < 1) onwards.start();
        done = false;
        steer();
        was = told.advanceWidth;
        Nav.push(pick);
        start = Math.max(0, chosen);
        const one = rows.itemAt(start);
        if (one) { list.jump(one.y - (list.height - one.height) / 2); list.first = scroll.to; one.forceActiveFocus(Qt.OtherFocusReason); }
    }
    // The row has the keys again at once, while the glass is still going.
    function leave() {
        if (done) return;
        glide.seeks = false; // it goes with its row, and does not let go of it first
        done = true;
        Nav.pop(pick);
    }
    function take(o) {
        if (done || o.can === false) return;
        onwards.stop();
        turned = 0;
        taking = true;
        write(o.value);
        taking = false;
        if (row instanceof Entry) row.become(true);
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

    // ---- Before it has come to rest ----
    // Until then its rows grow and pass under the pointer. Whatever is pointed at or pressed goes by
    // where they come to rest, or a quick press would find the wrong one, or none.
    readonly property bool coming: !done && (!settled || out.moving || grow.moving)
    onComingChanged: steer()
    onSettledChanged: steer()
    Connections { target: App; function onModeChanged() { pick.steer(); } }
    function at(x, y) {
        const h = drop.home, i = Math.floor((y - h.y - 10 + scroll.value) / each);
        return x < h.x || x >= h.x + h.width || y < h.y || y >= h.y + h.height ? null : rows.itemAt(Math.max(0, Math.min(rows.count - 1, i)));
    }
    function steer() {
        if (!came || done) return;
        glide.seeks = !App.mouse || !coming;
        if (glide.seeks) { glide.seek(); return; }
        const one = settled && over.hovered ? at(early.x + over.point.position.x, early.y + over.point.position.y) : null;
        glide.target = one && one.can ? one : null;
        if (glide.target && App.pointing) one.forceActiveFocus(Qt.MouseFocusReason);
    }
    MouseArea {
        id: early
        property Item row: null
        z: 1
        x: drop.home.x; y: drop.home.y; width: drop.home.width; height: drop.home.height
        enabled: pick.coming || pressed
        onPressed: e => row = pick.at(x + e.x, y + e.y)
        onReleased: e => { if (row && !pick.done && pick.at(x + e.x, y + e.y) === row) pick.take(row.option); }
    }
    Item { anchors.fill: early; z: 1; HoverHandler { id: over; enabled: pick.coming; onPointChanged: pick.steer(); onHoveredChanged: pick.steer() } }

    // Away from the row first, then to its full size along it. On the way back the other way round.
    // A drop is as wide as it is long on its way back, so it comes to a point.
    Spring {
        id: out
        to: pick.done ? 0 : 1
        response: App.reduced ? 0.09 : pick.drips ? pick.done ? 0.58 : 0.46 : pick.aside ? pick.done ? 0.3 : 0.36 : pick.done ? 0.4 : 0.44
        damping: pick.done ? 1 : pick.drips ? 0.7 : 0.8
        property real last: 0
        onValueChanged: {
            const was = last;
            last = value;
            if (pick.came && !pick.done && value > 0.96) pick.settled = true;
            if (!pick.came || !pick.done) return;
            if (pick.drips && was >= 0.15 && value < 0.15) give.push(2.3); // there it is
            if (!pick.aside && pick.row) pick.measure();
            const far = pick.aside || App.reduced ? value : pick.gone;
            pick.turned = Math.max(pick.turned, Math.min(1, (0.92 - far) / 0.9));
            pick.over();
        }
        onMovingChanged: pick.over()
    }
    Spring { id: grow; to: pick.done ? 0 : 1; response: App.reduced ? 0.09 : pick.drips ? pick.done ? 0.53 : 0.54 : pick.aside ? pick.done ? 0.2 : 0.46 : pick.done ? 0.36 : 0.54; damping: pick.done ? 1 : pick.drips ? 0.7 : 0.8 }
    // From the shape of its way out to that of its way back. Out as far as it goes both are the same, and
    // turned round anywhere else it goes over from one to the other.
    Spring { id: shut; to: pick.done && !pick.aside ? 1 : 0; response: 0.2; damping: 1; near: 0.002 }
    // The button, as the drop runs into it: it swells, and swings out. Its glass goes meanwhile.
    Spring { id: give; to: 0; response: 0.4; damping: 0.42; near: 0.002; onMovingChanged: pick.over() }
    Spring { id: glassy; to: pick.done && out.value < 0.1 ? 0 : 1; response: pick.done ? 0.34 : 0.14; damping: 1; near: 0.004; onMovingChanged: pick.over() }
    NumberAnimation { id: onwards; target: pick; property: "turned"; to: 1; duration: 120 } // it is opened again before that
    function over() {
        if (!came || !done) return;
        if (drips ? out.value < 0.02 && !give.moving && !glassy.moving : out.value < 0.02 || !out.moving) closed();
    }
    function soften(t) { return t * t * (3 - 2 * t); }
    // The first of the way it only gathers behind what was pressed.
    readonly property real seat: 0.07
    readonly property real gone: Math.max(0, (out.value - seat) / (1 - seat))
    readonly property real body: drips ? Math.max(0, Math.min(1, glassy.value)) : soften(Math.max(0, Math.min(1, (out.value - 0.015) / 0.12)))

    Shield { enabled: !pick.done; onOutside: pick.leave() }
    TapHandler { enabled: !pick.done; acceptedButtons: Qt.BackButton; onTapped: pick.leave() }

    // The row it belongs to stays lit.
    Rectangle {
        visible: !pick.drips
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
        color: Qt.rgba(0, 0, 0, 0.5 * Math.max(0, Math.min(1, pick.gone)))
    }

    // What a value in Settings takes up, which is what the glass comes out of there.
    // A shorter one that was chosen there does not make it narrower until the glass is back.
    property real was: 0
    readonly property real held: Math.max(was, told.advanceWidth) + 72
    TextMetrics { id: told; font.family: "Kumori Text"; font.pixelSize: Theme.body; text: pick.row && pick.row.value !== undefined ? pick.row.value : "" }

    // Where it may be drawn: from what it comes out of to a little past where it ends up. Beside a
    // panel, only from that panel's edge on.
    Item {
        id: drop
        readonly property real spare: pick.drips ? 64 : 24 // it swings out past its size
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
        readonly property rect root: pick.pill ? pick.from
            : Qt.rect(pick.from.x + pick.from.width - 10 - pick.held, pick.from.y + pick.from.height / 2 - 27, pick.held, 54)
        x: pick.aside ? pick.edge : Math.min(home.x, root.x) - spare
        y: pick.aside || !down ? home.y - spare : root.y - spare
        width: (pick.aside ? home.x + home.width : Math.max(home.x + home.width, root.x + root.width)) + spare - x
        height: (pick.aside || down ? home.y + home.height : root.y + root.height) + spare - y
        clip: pick.aside && (out.moving || grow.moving)
        opacity: App.reduced ? Math.max(0, Math.min(1, out.value)) : 1

        function between(a, b, t) { return a + (b - a) * t; }
        // It ends as a drop as large as what it came from. Until it is that short its near edge
        // stays where it is when open.
        readonly property vector4d shape: {
            const bx = home.x - x, by = home.y - y;
            if (App.reduced) return Qt.vector4d(bx, by, home.width, home.height);
            if (pick.drips) {
                const p = Math.max(0, out.value), w = Math.max(1, between(point, home.width, grow.value)), l = Math.max(1, between(point, home.height, Math.pow(p, 1.35)));
                const middle = between(root.x + root.width / 2, home.x + home.width / 2, grow.value) - x;
                // Clear of the button until it is nearly a point, and then up into its middle.
                const low = Math.max(0, Math.min(1, (0.36 - p) / 0.28)), up = low * low * (3 - 2 * low), at = root.y - y + (root.height - point) / 2;
                return Qt.vector4d(middle - w / 2, down ? between(by, at, up) : between(by + home.height - l, at, up), w, l);
            }
            const h = grow.value, v = pick.gone;
            if (shut.value > 0 && !pick.aside) {
                const a = Math.min(1, shut.value), on = slides(h, v), off = gathers(h, v);
                return Qt.vector4d(between(on.x, off.x, a), between(on.y, off.y, a), between(on.z, off.z, a), between(on.w, off.w, a));
            }
            if (!pick.aside) return slides(h, v);
            {
                const right = between(-8, bx + home.width, out.value), left = Math.min(bx, right - 60);
                const level = pick.from.y + pick.from.height / 2 - y;
                return Qt.vector4d(left, between(level - 30, by, h), right - left, Math.max(1, between(60, home.height, h)));
            }
        }
        // Out from a value in Settings.
        function slides(h, v) {
            const bx = home.x - x, by = home.y - y, rx = root.x - x, ry = root.y - y;
            const left = between(rx, bx, h), wide = Math.max(1, between(root.width, home.width, h));
            if (down) {
                const low = between(ry + root.height, by + home.height, v), top = Math.min(by, low - root.height);
                return Qt.vector4d(left, top, wide, low - top);
            }
            const top = between(ry, by, v);
            return Qt.vector4d(left, top, wide, Math.max(by + home.height, top + root.height) - top);
        }
        // And back: all of it towards the middle of the value.
        function gathers(h, v) {
            const p = Math.max(0, v), w = Math.max(1, between(least, home.width, Math.max(0, h))), l = Math.max(1, between(least, home.height, Math.pow(p, 1.35)));
            const by = home.y - y, middle = between(pick.from.x + pick.from.width - 46 - told.advanceWidth / 2, home.x + home.width / 2, h) - x;
            const low = Math.max(0, Math.min(1, (0.5 - p) / 0.4)), up = low * low * (3 - 2 * low), at = pick.from.y + pick.from.height / 2 - y - l / 2;
            return Qt.vector4d(middle - w / 2, down ? between(by, at, up) : between(by + home.height - l, at, up), w, l);
        }
        readonly property real least: 26
        readonly property real point: 44 // how large the drop is at its smallest
        // What it hangs from on the way, most of all half way out.
        readonly property real neck: App.reduced ? 0 : Math.max(0, pick.aside ? 4 * out.value * (1 - out.value) : 4 * pick.gone * (1 - pick.gone))
        readonly property point swell: Qt.point(0.7 * give.value, 1.6 * give.value)
        // A button is glass itself as long as its list is open. Behind a value in Settings there is
        // glass only on the way: it runs out into the list, and back.
        readonly property real held: Math.max(0, Math.min(1, (0.9 - pick.gone) / 0.45)) * (1 - Math.min(1, shut.value))
        // How far a drop and its button run into one another. It comes on slowly, or the list seems to
        // jump at its button as it sets off.
        readonly property real thread: { const t = Math.max(0, Math.min(1, (1 - out.value) / 0.6)); return 46 * t * t * (3 - 2 * t) * Math.max(0, Math.min(1, (out.value - 0.04) / 0.1)); }
        readonly property vector4d hold: App.reduced ? Qt.vector4d(0, 0, 0, 0)
            : pick.drips ? Qt.vector4d(root.x - x - root.width * swell.x / 2, root.y - y - root.height * swell.y / 2, root.width * (1 + swell.x), root.height * (1 + swell.y))
            : !pick.aside ? held <= 0.01 ? Qt.vector4d(0, 0, 0, 0) : risen()
            : neck <= 0 ? Qt.vector4d(0, 0, 0, 0) : Qt.vector4d(-60, pick.from.y + pick.from.height / 2 - y - 34, 50 + 16 * neck, 68)

        // In Settings: a mound on the list that rises over the value and sinks back into it. It stands with
        // its foot well inside, and in a little from where both end, since two edges in line that run into
        // one another bulge out past them.
        function risen() {
            const sunk = 1 - held, ry = root.y - y, end = shape.y + shape.w, foot = 60, narrow = root.width * 0.22 * sunk;
            const left = root.x - x + narrow, wide = root.width - 2 * narrow - (1 - 0.5 * sunk) * 18 * neck;
            if (down) {
                const top = between(ry, shape.y + foot / 2, sunk), low = Math.min(end, Math.max(ry + root.height, shape.y + foot));
                return Qt.vector4d(left, top, wide, low - top);
            }
            const low = between(ry + root.height, end - foot / 2, sunk), top = Math.max(shape.y, Math.min(ry, end - foot));
            return Qt.vector4d(left, top, wide, low - top);
        }

        Glass {
            anchors.fill: parent
            opacity: pick.aside || App.reduced ? 1 : pick.drips ? pick.body : pick.body * (1 - shut.value * (1 - pick.soften(Math.max(0, Math.min(1, (pick.gone - 0.16) / 0.3)))))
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
            corners: Qt.point(pick.aside ? 30 : drop.root.height / 2, 30)
            shapeA: drop.shape
            shapeB: drop.hold
            melt: Qt.point(pick.drips ? drop.thread : (pick.aside ? 56 : 30) * drop.neck, 0)
        }
        MouseArea { anchors.fill: panel; enabled: !pick.done; acceptedButtons: Qt.AllButtons } // a press between its rows is not one outside it

        Item {
            id: panel
            x: drop.shape.x; y: drop.shape.y
            width: drop.shape.z; height: drop.shape.w
            // The words shrink with the glass, and are gone before it closes over them. However short the
            // list is: on the way back that goes by how far it has got, and not by its size.
            readonly property real small: Math.min(width / drop.wide, height / drop.tall)
            readonly property real gone: pick.soften(Math.max(0, Math.min(1, (0.97 - out.value) / 0.37)))
            readonly property real here: pick.aside ? 1 : pick.soften(Math.max(0, Math.min(1, (out.value - 0.05) / 0.25))) // nor on its way out
            opacity: Math.max(0, Math.min(1, (small - 0.3) / 0.36)) * here * (1 - gone * Math.max(0, Math.min(1, shut.value)))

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
                transformOrigin: Item.TopLeft
                scale: panel.small
                x: (panel.width - width * scale) / 2
                y: pick.aside || drop.down ? 10 * scale : panel.height - (height + 10) * scale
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
                                followsPointer: !pick.coming && !pick.done // or one on its way back takes the keys from the page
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
                    Glide { id: glide; on: !App.mouse || pick.settled; carried: scroll.moving && Math.abs(scroll.speed) > 140; inset: 0; radius: 20; strength: 0.13 }
                }
            }
        }
    }

    // What was pressed, over the glass that comes out from behind it. A button is drawn once more, and
    // gives with the drop; a value is lent by its row, so that it is as sharp and as bright as ever.
    Item {
        id: lent
        z: 2
        enabled: false
        transformOrigin: Item.TopLeft
    }
    Item {
        id: stand
        z: 2
        visible: pick.drips
        x: drop.root.x; y: drop.root.y
        width: drop.root.width; height: drop.root.height
        transform: Scale { origin.x: stand.width / 2; origin.y: stand.height / 2; xScale: 1 + drop.swell.x; yScale: 1 + drop.swell.y }
        Rectangle { anchors.fill: parent; radius: height / 2; color: "#ffffff"; opacity: 0.085 * Math.max(0, Math.min(1, out.value)) }
        // On the window's own pixels, so that its words stay as sharp as they were.
        ShaderEffectSource {
            readonly property real atX: Math.floor(stand.x * Theme.density) / Theme.density
            readonly property real atY: Math.floor(stand.y * Theme.density) / Theme.density
            readonly property real k: pick.row ? pick.from.width / pick.row.width : 1
            x: atX - stand.x; y: atY - stand.y
            textureSize: Theme.pixels(stand.width + 2 / Theme.density, stand.height + 2 / Theme.density)
            width: textureSize.width / Theme.density; height: textureSize.height / Theme.density
            sourceItem: stand.visible ? pick.row : null
            hideSource: true
            sourceRect: Qt.rect((atX - pick.from.x) / k, (atY - pick.from.y) / k, width / k, height / k)
        }
    }
}
