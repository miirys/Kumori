import QtQuick
import QtQuick.Effects
import Kumori

// Who is signed in, on glass that runs out of the round picture at the top like a drop, and back
// into it. Moves as Pick does.
FocusScope {
    id: menu
    property Item button           // the picture it hangs from; has a `shine`
    property bool done: true
    property bool came: false      // its springs also speak up while it is being made
    property string reload: App.model.loading ? "running" : ""
    readonly property rect from: Qt.rect(button.x, button.y, button.width, button.height)
    signal settingsAsked()
    signal signOutAsked()
    signal closed()
    anchors.fill: parent

    Component.onCompleted: { out.snap(0); grow.snap(0); come(); }
    Component.onDestruction: Nav.pop(menu)
    // Also on its way back into the picture.
    function come() {
        if (!done) return;
        came = true;
        done = false;
        Nav.push(menu);
        first.forceActiveFocus(Qt.OtherFocusReason);
    }
    // The button has the keys again at once, while the glass is still going.
    function leave() {
        if (done) return;
        done = true;
        Nav.pop(menu);
    }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()
    Keys.onPressed: e => {
        if (e.key !== Qt.Key_Left && e.key !== Qt.Key_Right && e.key !== Qt.Key_Up && e.key !== Qt.Key_Down) return;
        e.accepted = true;
        if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) App.move(rows, e.key);
    }

    // Away from the picture first, then to its full size.
    Spring { id: out; to: menu.done ? 0 : 1; response: App.reduced ? 0.09 : menu.done ? 0.26 : 0.36; damping: menu.done ? 1 : 0.8; onValueChanged: if (menu.came && menu.done && value < 0.02) menu.closed(); onMovingChanged: if (menu.came && menu.done && !moving) menu.closed() }
    Spring { id: grow; to: menu.done ? 0 : 1; response: App.reduced ? 0.09 : menu.done ? 0.24 : 0.46; damping: menu.done ? 1 : 0.8 }
    readonly property real shown: Math.max(0, Math.min(1, out.value))

    Shield { enabled: !menu.done; onOutside: menu.leave() }
    TapHandler { enabled: !menu.done; acceptedButtons: Qt.BackButton; onTapped: menu.leave() }

    Behind { id: behind; page: Nav.page; area: Qt.rect(drop.x - 24, drop.y - 24, drop.width + 48, drop.height + 48) }

    RectangularShadow {
        x: drop.x + drop.shape.x; y: drop.y + drop.shape.y; width: drop.shape.z; height: drop.shape.w
        radius: 30; blur: 50; offset.y: 14
        color: Qt.rgba(0, 0, 0, 0.5 * menu.shown)
    }

    // Where it may be drawn: from the picture to a little past where it ends up.
    Item {
        id: drop
        readonly property real spare: 24
        readonly property rect home: Qt.rect(menu.from.x + menu.from.width - 480, menu.from.y + menu.from.height + 14, 480, body.height + 40)
        x: home.x - spare
        y: menu.from.y - spare
        width: home.width + 2 * spare
        height: home.y + home.height + spare - y
        opacity: App.reduced ? menu.shown : 1

        function between(a, b, t) { return a + (b - a) * t; }
        // It starts out of sight behind the picture, and hangs from there on the way.
        readonly property vector4d seed: Qt.vector4d(menu.from.x - x + 4, spare + 4, menu.from.width - 8, menu.from.height - 8)
        readonly property vector4d shape: {
            const a = seed, h = App.reduced ? 1 : grow.value, v = App.reduced ? 1 : out.value;
            return Qt.vector4d(between(a.x, spare, h), between(a.y, home.y - y, v), Math.max(1, between(a.z, home.width, h)), Math.max(1, between(a.w, home.height, v)));
        }
        readonly property real neck: App.reduced ? 0 : Math.max(0, 4 * out.value * (1 - out.value))

        // Titles pass under it, and words bent upside down in its edge read as a mistake. It shows
        // no more than their light.
        Glass {
            anchors.fill: parent
            under: behind.frost
            liquid: true
            shade: under ? "#0e0e10" : "#262628"
            tint: under ? 0.45 : 0.98
            lift: under ? 0.04 : 0
            most: 0.3
            rim: 0.9
            reach: 16
            radius: 30
            corners: Qt.point(30, 30)
            shapeA: drop.shape
            shapeB: drop.neck > 0 ? drop.seed : Qt.vector4d(0, 0, 0, 0)
            melt: Qt.point(56 * drop.neck, 0)
        }
        MouseArea { anchors.fill: panel; enabled: !menu.done; acceptedButtons: Qt.AllButtons } // a press between its rows is not one outside it

        Item {
            id: panel
            x: drop.shape.x; y: drop.shape.y
            width: drop.shape.z; height: drop.shape.w
            clip: out.moving || grow.moving
            opacity: Math.max(0, Math.min(1, out.value * 1.8 - 0.7))

            Column {
                id: body
                // Its words stay where they are while the glass opens around them.
                x: drop.spare - panel.x
                y: 28
                width: drop.home.width

                // The picture, the hours and the icons of the rows share one left edge.
                Item {
                    width: parent.width
                    height: 76
                    Portrait { id: large; x: 28; size: 76 }
                    Column {
                        anchors { left: large.right; leftMargin: 18; right: parent.right; rightMargin: 28; verticalCenter: parent.verticalCenter }
                        Words { visible: text !== ""; width: parent.width; text: App.model.userName; size: Theme.callout; weight: Font.DemiBold }
                        Words { visible: text !== ""; width: parent.width; text: App.model.tier; size: Theme.detail; color: Theme.secondary }
                    }
                }
                Item { visible: time.visible; width: 1; height: 24 }
                Hours { id: time; x: 28; width: parent.width - 56; run: menu.came }
                Item { width: 1; height: 16 }
                Item {
                    x: 10
                    width: parent.width - 20
                    height: rows.height
                    Column {
                        id: rows
                        width: parent.width
                        Line { id: first; label: "Account Settings"; icon: "user-circle"; onClicked: { menu.leave(); menu.settingsAsked(); } }
                        Line {
                            label: "Reload Library"
                            icon: "arrow-clockwise"
                            value: menu.reload === "running" ? "Reloading\u2026" : menu.reload === "done" ? "Up to date" : menu.reload === "failed" ? "Couldn\u2019t reload" : ""
                            onClicked: { if (menu.reload === "running") return; menu.reload = "running"; App.model.load(); if (!App.model.loading) menu.reload = "done"; }
                        }
                        Line { label: "Sign Out"; icon: "sign-out"; danger: true; onClicked: { menu.leave(); menu.signOutAsked(); } }
                    }
                    readonly property Item focused: Window.activeFocusItem
                    Glide {
                        readonly property Item row: { const f = parent.focused; return f && f.parent === rows ? f : null; }
                        target: row
                        on: row !== null && row.lit
                        inset: 0
                        radius: 20
                        strength: 0.13
                    }
                }
            }
        }
    }

    // The button again, over the glass that comes out from behind it.
    Portrait {
        x: menu.from.x; y: menu.from.y; size: menu.from.width
        scale: menu.button.scale
        shine: menu.button.shine
        opacity: menu.button.opacity
        Accessible.ignored: true
    }

    Connections {
        target: App.model
        function onLoadingChanged() { if (!App.model.loading && menu.reload === "running") menu.reload = App.model.problem ? "failed" : "done"; }
    }

    component Line: Press {
        id: line
        property string icon
        property string value
        property bool danger: false
        readonly property color ink: danger ? Theme.mix(Theme.primary, Theme.danger, warm.value) : Theme.primary
        Spring { id: warm; to: line.lit ? 1 : 0; response: App.reduced ? 0.09 : 0.24; damping: 1 }
        width: parent.width
        height: 60
        enabled: !menu.done
        Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; name: line.icon; size: 28; color: line.ink }
        Words { x: 64; anchors.verticalCenter: parent.verticalCenter; text: line.label; size: Theme.caption + 1; weight: Font.Medium; color: line.ink }
        Words { anchors.right: parent.right; anchors.rightMargin: 18; anchors.verticalCenter: parent.verticalCenter; text: line.value; size: Theme.detail - 1; color: Theme.secondary }
    }
}
