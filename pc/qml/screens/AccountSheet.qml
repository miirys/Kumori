import QtQuick
import QtQuick.Effects
import QtQuick.Window
import QtWayland.Compositor
import QtWayland.Compositor.XdgShell
import Kumori

// NVIDIA's sign-in, over the page. The page itself is drawn by a helper outside Kumori (see account/),
// which has this panel for a screen. Its title says how far it is, where, and what pointer it wants.
// Only on Linux, so nothing may load this without the helper.
FocusScope {
    id: sheet
    signal closed()
    readonly property alias behind: behind
    readonly property string socket: App.model.accountDisplay() // the screen its page is shown on
    readonly property string list: App.model.accountHistory
    property XdgToplevel web: null
    property WaylandSurface surface: null
    readonly property var said: (web?.title ?? "").split(" ")
    // On the way out it stays as it is, or the wheel would turn up for a moment.
    readonly property bool shown: swell.open ? said[0] === "sign-in" && list === "reading" : was
    property bool was: false
    readonly property bool deeper: shown && said[3] === "back"
    readonly property size pixels: Qt.size(Math.round(place.width * Theme.density), Math.round(place.height * Theme.density))
    Component.onCompleted: { Nav.push(sheet); swell.open = true; App.enter(sheet); }
    Component.onDestruction: { view.shellSurface = null; App.model.endAccountSignIn(); Nav.pop(sheet); }
    onListChanged: if (list === "ok") leave();
    // The list under it may still follow the pointer and take the focus, and then Escape would go to the page.
    onActiveFocusChanged: if (!activeFocus) Qt.callLater(hold)
    function hold() { if (swell.open && !activeFocus && Nav.scope === sheet) App.enter(sheet); }
    onShownChanged: if (shown) view.takeFocus()
    function leave() { was = shown; swell.open = false; }
    function again() { late = false; web = null; App.model.signInToAccount(place.name); }
    // It says so by itself when it fails. This is for when it says nothing at all.
    property bool late: false
    onFailedChanged: if (failed && swell.open) retry.forceActiveFocus(Qt.OtherFocusReason)
    readonly property bool failed: late || list === "error" || list === "broken"
    Timer { interval: 60000; running: !sheet.failed && !sheet.web; onTriggered: sheet.late = true }
    Timer { interval: 3000; running: !screen.created; onTriggered: sheet.late = true }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; waits: true; onGone: sheet.closed() }
    Behind { id: behind; page: Nav.page; haze: 64 }
    Shield { onOutside: sheet.leave() }
    TapHandler { acceptedButtons: Qt.BackButton; onTapped: sheet.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: (behind.clear ? 0.42 : 0.6) * swell.shown }

    // On whole pixels, or the page in it, which is a picture, is a little soft.
    function whole(v) { return Math.round(v * Theme.density) / Theme.density; }
    Item {
        x: sheet.whole((parent.width - width) / 2)
        y: sheet.whole((parent.height - height) / 2)
        width: 800
        height: Math.min(Theme.h - 96, 1000)
        opacity: swell.shown
        scale: swell.grow
        Sheet { anchors.fill: parent; behind: sheet.behind }

        Corner { x: 28; visible: sheet.deeper; label: "Back"; icon: "arrow-left"; onClicked: { screen.defaultSeat.sendKeyEvent(Qt.Key_Back, true); screen.defaultSeat.sendKeyEvent(Qt.Key_Back, false); view.takeFocus(); } }
        // Whose page it is, as an address bar would say.
        Words { anchors.horizontalCenter: parent.horizontalCenter; y: 28 + (60 - height) / 2; text: sheet.shown ? sheet.said[1] : ""; size: Theme.detail; color: Theme.tertiary }
        Corner { id: close; x: parent.width - width - 28; label: "Close"; icon: "x"; onClicked: sheet.leave() }

        Item {
            id: place
            readonly property string name: sheet.socket.split("/").pop()
            x: sheet.whole(72)
            y: sheet.whole(104)
            width: sheet.whole(parent.width - 2 * x)
            height: sheet.whole(parent.height - y - 36)
            clip: true
            // NVIDIA's page lies on the glass. The others bring a ground of their own, which gets round corners.
            layer.enabled: sheet.shown && !/^login\.(nvgs\.)?nvidia\.com$/.test(sheet.said[1])
            layer.textureSize: sheet.pixels
            layer.effect: MultiEffect { maskEnabled: true; maskSource: round; maskThresholdMin: 0.5; maskSpreadAtMin: 1 }
            ShellSurfaceItem {
                id: view
                transformOrigin: Item.TopLeft
                scale: 1 / Theme.density
                autoCreatePopupItems: true
                enabled: sheet.shown && swell.open
                opacity: sheet.shown ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: App.reduced ? 90 : 260; easing.type: Easing.OutCubic } }
                Keys.onPressed: e => {
                    if (e.key === Qt.Key_Escape) { e.accepted = true; sheet.leave(); return; }
                    // The page has a clipboard of its own, which gets what is on the computer's when it is asked for.
                    if (e.matches(StandardKey.Paste)) App.lendClipboard(screen);
                }
                HoverHandler { cursorShape: ({ pointer: Qt.PointingHandCursor, text: Qt.IBeamCursor, "not-allowed": Qt.ForbiddenCursor })[sheet.said[2]] ?? Qt.ArrowCursor }
            }
        }
        Item {
            id: round
            anchors.fill: place
            visible: false
            layer.enabled: place.layer.enabled
            layer.textureSize: sheet.pixels
            Rectangle { anchors.fill: parent; radius: 28 }
        }
        Column {
            anchors.centerIn: parent
            spacing: 28
            visible: opacity > 0
            opacity: sheet.shown ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 180 } }
            Spinner { visible: !sheet.failed; anchors.horizontalCenter: parent.horizontalCenter }
            Words { visible: sheet.failed || sheet.said[0] === "reading" || sheet.list === "ok"; anchors.horizontalCenter: parent.horizontalCenter; text: !sheet.failed ? "Loading playtime" : sheet.list === "error" ? "Can\u2019t reach NVIDIA" : "The sign-in didn\u2019t start"; size: Theme.body }
            Action { id: retry; visible: sheet.failed; anchors.horizontalCenter: parent.horizontalCenter; under: sheet.behind.clear; over: sheet.behind.frost; text: "Try Again"; onClicked: sheet.again() }
        }
    }

    // After all that shows something of it, since they go in this order: a view that outlives its compositor
    // asks it who the pointer was on, and that ended Kumori when the sign-in was closed.
    WaylandCompositor {
        id: screen
        socketName: sheet.socket
        onCreatedChanged: if (created) sheet.again()
        WaylandOutput { window: sheet.Window.window; sizeFollowsWindow: true; availableGeometry: Qt.rect(0, 0, sheet.pixels.width, sheet.pixels.height) } // it takes up all of that
        XdgShell {
            onToplevelCreated: (toplevel, surface) => {
                sheet.web = toplevel;
                sheet.surface = surface.surface;
                view.shellSurface = surface;
            }
        }
    }

    component Corner: Press {
        id: corner
        property string icon
        y: 28
        width: 60
        height: 60
        Rectangle { anchors.fill: parent; radius: height / 2; color: corner.hovered || corner.activeFocus && !App.mouse ? "#2effffff" : "#14ffffff"; Behavior on color { ColorAnimation { duration: 110 } } }
        Icon { anchors.centerIn: parent; name: corner.icon; size: 28 }
    }
}
