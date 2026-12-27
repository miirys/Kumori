import QtQuick
import QtQuick.Window
import Kumori

// The menu's page for what is done to the picture. At first the profile in use and its filters. The
// profiles, the filters there are to add and a new name are each one step further in, and Back or
// Escape goes the same way out again.
Item {
    id: overlay
    property bool now: false        // the page is open
    property real corner            // of the highlight
    property real room              // the most it may be tall
    property point rests            // where it lies on the stage, once it does
    readonly property bool marks: true // its highlight goes along as it scrolls
    readonly property var filters: App.filters
    readonly property var stack: filters.stack
    readonly property string profile: filters.profiles[filters.profile] ?? ""
    readonly property bool empty: stack.length === 0
    property string opened          // the kind that shows what it can be set to
    property string step: "filters"
    readonly property int depth: page(step).deep
    property int was: 0             // how deep the step before this one lies
    signal wantsGone(string name)   // the menu asks first

    implicitHeight: Math.min(page(step).tall, room)
    height: implicitHeight

    onNowChanged: if (!now) filters.bare = false
    Component.onDestruction: filters.bare = false

    function page(name) { return name === "filters" ? main : name === "profiles" ? profiles : name === "add" ? more : naming; }
    function go(to, quietly) {
        if (to === step) return;
        const from = step;
        was = depth;
        step = to;
        page(to).jump(0);
        if (quietly) return;
        // Back on what opened it, otherwise on what the page is about.
        const row = to === "filters" ? (from === "add" && !empty ? adding : null) : to === "profiles" && from === "name" ? renaming : null;
        if (row && row.visible) row.forceActiveFocus(Qt.OtherFocusReason); else App.enter(page(to));
        page(to).show(Window.window.activeFocusItem);
    }
    function back() {
        if (step !== "filters") { go(step === "name" ? "profiles" : "filters"); return true; }
        const f = holder(Window.window.activeFocusItem);
        if (!f || opened !== f.kind.id) return false;
        opened = "";
        f.row.forceActiveFocus(Qt.OtherFocusReason);
        return true;
    }
    Keys.onEscapePressed: e => e.accepted = back()
    Keys.onBackPressed: e => e.accepted = back()
    // The filter something is part of.
    function holder(item) { for (let i = item; i && i !== overlay; i = i.parent) if (i.kind !== undefined && i.turned !== undefined) return i; return null; }
    function filterOf(id) { for (let i = 0; i < rows.count; ++i) if (rows.itemAt(i).kind.id === id) return rows.itemAt(i); return null; }
    function turn(f) {
        opened = opened === f.kind.id ? "" : f.kind.id;
        if (opened) main.show(f);
    }
    function add(id) {
        filters.on = true; // or nothing would be seen of it
        filters.add(id);
        opened = id;
        go("filters", true);
        const f = filterOf(id);
        f.row.forceActiveFocus(Qt.OtherFocusReason);
        main.show(f);
    }
    function erase() {
        filters.erase(filters.profile);
        opened = "";
        App.enter(profiles);
    }
    function remove(f) {
        // The keys go to what comes up in its place.
        let next = null, seen = false;
        for (let i = 0; i < rows.count; ++i) {
            const o = rows.itemAt(i);
            if (o === f) { seen = true; if (next) continue; }
            else if (o.open && (!seen || !next || !next.after)) next = { row: o.row, after: seen };
        }
        opened = "";
        filters.remove(f.kind.id);
        if (next) next.row.forceActiveFocus(Qt.OtherFocusReason);
        else start.forceActiveFocus(Qt.OtherFocusReason);
    }

    // ---- The filters ----
    Step {
        id: main
        name: "filters"
        Line { landing: !overlay.empty; title: "Profile"; value: overlay.profile; chevron: true; onClicked: overlay.go("profiles") }
        Fold {
            open: !overlay.empty
            Column {
                width: parent.width
                Line { title: "Show Overlay"; toggles: true; on: overlay.filters.on; onClicked: overlay.filters.on = !overlay.filters.on }
                Line {
                    title: "Hold to Compare"
                    enabled: overlay.filters.on && overlay.stack.some(f => f.on)
                    onPressedChanged: overlay.filters.bare = pressed
                }
                Note { text: "Filters" }
            }
        }
        Repeater {
            id: rows
            model: overlay.filters.kinds
            StreamFilter {
                required property var modelData
                kind: modelData
                now: overlay.stack.find(f => f.id === kind.id) ?? null
                wide: overlay.opened === kind.id
                enabled: open && overlay.filters.on
                strength: overlay.filters.on ? 1 : 0.38
                onTurned: overlay.turn(this)
                onRemoved: overlay.remove(this)
            }
        }
        Fold {
            open: !overlay.empty && overlay.stack.length < overlay.filters.kinds.length
            Line { id: adding; title: "Add Filter"; tail: "plus"; onClicked: overlay.go("add") }
        }
        // Nothing in it yet.
        Fold {
            open: overlay.empty
            Item {
                width: parent.width
                height: words.height + 132
                Column {
                    id: words
                    x: 28
                    y: 18
                    width: parent.width - 56
                    spacing: 6
                    Words { width: parent.width; text: "No Filters Yet"; size: 36; weight: Font.Bold; Accessible.role: Accessible.Heading }
                    Words { width: parent.width; text: "Add one and see at once what it does to the game."; size: Theme.caption; color: "#d2d2d2"; wrapMode: Text.WordWrap }
                }
                Action { id: start; landing: true; x: 16; y: words.y + words.height + 26; width: parent.width - 32; bright: true; text: "Add Filter"; textSize: Theme.caption + 1; onClicked: overlay.go("add") }
            }
        }
    }

    // ---- The profiles ----
    Step {
        id: profiles
        name: "profiles"
        deep: 1
        Up { title: "Profiles" }
        Repeater {
            model: overlay.filters.profiles.length
            Line {
                required property int index
                readonly property bool chosen: index === overlay.filters.profile
                landing: chosen
                tail: "check"
                tailed: chosen
                title: overlay.filters.profiles[index] ?? ""
                Accessible.role: Accessible.RadioButton
                Accessible.checked: chosen
                onClicked: overlay.filters.pick(index)
            }
        }
        Line { title: "New Profile"; tail: "plus"; enabled: !profiles.full; detail: enabled ? "" : "Delete one to make room"; onClicked: { if (overlay.filters.create() < 0) return; overlay.opened = ""; overlay.go("filters"); } }
        Line {
            title: "Import from Clipboard"
            enabled: !profiles.full
            onClicked: {
                const name = overlay.filters.paste();
                missing.open = name === "";
                if (name === "") { profiles.show(missing); return; }
                overlay.opened = "";
                overlay.go("filters");
            }
        }
        Fold {
            id: missing
            readonly property bool stale: overlay.step !== "profiles"
            onStaleChanged: if (stale) open = false
            Item {
                width: parent.width
                height: why.height + 26
                Words { id: why; x: 28; y: 2; width: parent.width - 56; text: "There is no Kumori profile on the clipboard. Copy the text someone exported, then import it again."; size: Theme.detail; color: "#d2d2d2"; wrapMode: Text.WordWrap; Accessible.role: Accessible.AlertMessage }
            }
        }
        Note { text: overlay.profile }
        Press {
            id: sharing
            property bool copied: false
            readonly property bool glides: true
            width: parent.width
            height: 66
            label: said.text
            onClicked: { overlay.filters.copy(overlay.filters.profile); copied = true; over.restart(); }
            Timer { id: over; interval: 2200; onTriggered: sharing.copied = false }
            Swap { id: said; x: 28; anchors.verticalCenter: parent.verticalCenter; weight: Font.Medium; text: sharing.copied ? "Copied to Clipboard" : "Export to Clipboard" }
            Icon { x: parent.width - 28 - width; anchors.verticalCenter: parent.verticalCenter; name: "check"; size: 28; opacity: Math.max(0, Math.min(1, tick.value)); scale: App.reduced ? 1 : 0.5 + 0.5 * tick.value; visible: opacity > 0.004 }
            Spring { id: tick; to: sharing.copied ? 1 : 0; response: App.reduced ? 0.09 : 0.34; damping: sharing.copied ? 0.62 : 1 }
        }
        Line { id: renaming; title: "Rename"; onClicked: overlay.go("name") }
        Line { title: "Delete Profile"; danger: true; enabled: overlay.filters.profiles.length > 1; onClicked: overlay.wantsGone(overlay.profile) }
    }

    // ---- What can be added ----
    Step {
        id: more
        name: "add"
        deep: 1
        Up { title: "Add Filter" }
        Repeater {
            model: overlay.filters.kinds
            Line {
                required property var modelData
                required property int index
                there: !overlay.stack.some(f => f.id === modelData.id)
                landing: overlay.filters.kinds.findIndex(k => !overlay.stack.some(f => f.id === k.id)) === index
                title: modelData.title
                onClicked: overlay.add(modelData.id)
            }
        }
    }

    // ---- Another name ----
    Step {
        id: naming
        name: "name"
        deep: 2
        onNowChanged: if (now) { field.text = overlay.profile; field.selectAll(); }
        function save() { overlay.filters.rename(overlay.filters.profile, field.text); overlay.go("profiles"); }
        Up { title: "Rename" }
        Item {
            width: parent.width
            height: 190 + (letters.visible ? letters.height + 18 : 0)
            Rectangle {
                x: 16; y: 8
                width: parent.width - 32
                height: 76
                radius: 24
                color: field.activeFocus ? "#52000000" : "#33000000"
                TextInput {
                    id: field
                    readonly property bool landing: !App.pad
                    anchors { left: parent.left; right: parent.right; margins: 24; verticalCenter: parent.verticalCenter }
                    activeFocusOnTab: true
                    font.family: "Kumori Text"
                    font.pixelSize: Theme.body
                    color: Theme.primary
                    selectionColor: "#66ffffff"
                    selectedTextColor: Theme.primary
                    selectByMouse: true
                    clip: true
                    maximumLength: 32
                    Accessible.name: "Profile name"
                    Keys.onReturnPressed: if (!App.pad || !letters.first()) naming.save()
                    Keys.onEnterPressed: naming.save()
                    Words { visible: !field.text && !field.preeditText; text: "Profile name"; color: Theme.secondary; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Letters { id: letters; x: 16; y: 102; width: parent.width - 32; tall: 54; into: field }
            Action { x: 16; y: letters.y + (letters.visible ? letters.height + 18 : 0); width: parent.width - 32; bright: true; text: "Save"; textSize: Theme.caption + 1; enabled: field.text.trim() !== "" || activeFocus; onClicked: if (field.text.trim() !== "") naming.save() }
        }
    }

    // ---- What the steps are made of ----
    component Line: Entry {
        id: line
        property bool there: true
        property string tail        // a sign at its end
        property bool tailed: true  // which may come and go
        readonly property real goal: there ? height : 0
        soft: "#dedede"
        height: 66
        visible: there
        data: Icon {
            x: line.width - 28 - width
            anchors.verticalCenter: parent.verticalCenter
            size: 28
            name: line.tail
            opacity: line.tailed ? 1 : 0
            scale: line.tailed || App.reduced ? 1 : 0.6
            Behavior on opacity { NumberAnimation { duration: 90 } }
            Behavior on scale { NumberAnimation { duration: 140; easing.type: Easing.OutBack } }
        }
    }
    component Note: Words { x: 28; topPadding: 20; bottomPadding: 6; width: parent ? parent.width - 56 : 0; size: 21; weight: Font.DemiBold; color: "#c4c4c4"; Accessible.role: Accessible.Heading }
    component Up: Line { icon: "arrow-left"; label: "Back"; onClicked: overlay.back() }

    component Step: Page {
        id: step
        property string name
        property int deep: 0
        readonly property bool now: overlay.step === name
        default property alias rows: list.data
        // How tall its rows are together once they have settled. The glass goes there at once.
        readonly property real tall: { let h = 0; for (const c of list.children) h += c.goal ?? c.height; return h; }
        // On whole pixels, so that its words are as sharp in a layer as without one.
        x: Math.round(overlay.rests.x * Theme.density) / Theme.density - overlay.rests.x
        y: Math.round(overlay.rests.y * Theme.density) / Theme.density - overlay.rests.y
        width: Math.floor(overlay.width * Theme.density) / Theme.density
        height: Math.floor(overlay.room * Theme.density) / Theme.density
        // Where it is going at once, but no less than it still is, so that nothing jumps.
        contentHeight: Math.max(tall, list.height)
        barWidth: 22
        current: now && overlay.now
        enabled: now
        visible: now || opacity > 0.004
        Spring { id: how; to: step.now ? 1 : 0; response: App.reduced ? 0.09 : step.now ? 0.36 : 0.14; damping: 1 }
        opacity: now ? Math.max(0, how.value * 1.5 - 0.5) : how.value
        // Further in lies to the right.
        readonly property int side: deep > (now ? overlay.was : overlay.depth) ? 1 : -1
        transform: Translate { x: App.reduced ? 0 : step.side * 28 * (1 - how.value) }

        layer.enabled: most > 0.5 || opacity < 1 && opacity > 0
        layer.textureSize: Theme.pixels(width, height)
        layer.effect: ShaderEffect {
            readonly property point ends: Qt.point(Math.min(1, step.at / 40), Math.min(1, Math.max(0, step.most - step.at) / 40))
            readonly property real reach: 44 / Math.max(1, height)
            fragmentShader: "qrc:/shaders/thin.frag.qsb"
        }

        // Brings one of its rows, or part of one, into view, where it will be once all is settled.
        function show(item) {
            let c = item;
            while (c && c.parent !== list) c = c.parent;
            if (!c) return;
            let y = item === c ? 0 : item.mapToItem(c, 0, 0).y;
            for (const o of list.children) { if (o === c) break; y += o.goal ?? o.height; }
            const tall = item === c ? c.goal ?? c.height : item.height;
            if (y - 40 < to) scrollTo(y - 40);
            else if (y + tall + 40 > to + height) scrollTo(Math.min(y - 40, y + tall + 40 - height));
        }
        readonly property Item focused: Window.activeFocusItem
        onFocusedChanged: if (focused && now && !App.mouse) show(focused)

        Item {
            width: step.width
            height: list.height
            Column { id: list; width: parent.width }
            Glide {
                readonly property Item row: {
                    const f = step.focused;
                    if (!f || f.glides !== true) return null;
                    for (let i = f.parent; i; i = i.parent) if (i === list) return f;
                    return null;
                }
                target: row
                on: row !== null && row.lit && step.now
                inset: 0
                radius: overlay.corner
                strength: 0.13
            }
        }
    }
}
