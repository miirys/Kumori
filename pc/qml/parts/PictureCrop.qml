import QtQuick
import Kumori

// Moves and zooms the player's picture under a round window. What is seen through that is what
// they get.
FocusScope {
    id: crop
    property bool done: false
    signal closed()

    readonly property real hole: 540                // the window, across
    // The picture at its smallest just fills the window. Its middle is where places are counted from.
    readonly property real least: Math.min(art.implicitWidth, art.implicitHeight)
    readonly property bool ready: art.status === Image.Ready && least > 0
    readonly property size span: ready ? Qt.size(art.implicitWidth * hole / least, art.implicitHeight * hole / least) : Qt.size(hole, hole)
    // Up to six times as large, and no further than a picture has something to show.
    readonly property real most: ready ? Math.max(0, Math.log2(Math.min(6, least / 96))) : 0
    readonly property real zoom: Math.pow(2, Math.max(0, near.value))
    // What lies in the middle of the window: a place in the picture that is held where it is in the
    // window, `hold`, for as long as the zoom changes.
    property point hold: Qt.point(0, 0)
    readonly property real x_: bound(across.value - hold.x / zoom, span.width, zoom) + pullX.value / zoom
    readonly property real y_: bound(down.value - hold.y / zoom, span.height, zoom) + pullY.value / zoom

    function bound(at, wide, z) { const far = Math.max(0, wide / 2 - hole / 2 / z); return Math.max(-far, Math.min(far, at)); }
    function clamp(v, a, b) { return Math.max(a, Math.min(b, v)); }

    // Starts where it was left.
    onReadyChanged: if (ready) Qt.callLater(place) // once all that follows from it is known
    Component.onCompleted: { Nav.push(crop); swell.open = true; view.forceActiveFocus(Qt.OtherFocusReason); if (ready) Qt.callLater(place); }
    Component.onDestruction: Nav.pop(crop)
    function place() {
        const part = Profile.cut, whole = part.width <= 0;
        near.snap(whole ? 0 : clamp(Math.log2(hole / (part.width * span.width)), 0, most));
        across.snap(whole ? 0 : (part.x + part.width / 2 - 0.5) * span.width);
        down.snap(whole ? 0 : (part.y + part.height / 2 - 0.5) * span.height);
    }
    // In shares of the picture, as it will be once all of this has come to rest.
    function cut() {
        const z = Math.pow(2, near.to), w = hole / z;
        const x = bound(across.to - hold.x / z, span.width, z), y = bound(down.to - hold.y / z, span.height, z);
        return Qt.rect(0.5 + (x - w / 2) / span.width, 0.5 + (y - w / 2) / span.height, w / span.width, w / span.height);
    }
    function leave() { if (done) return; done = true; swell.open = false; }

    // Zooms, in doublings, towards a place in the window. It goes on from wherever it is.
    function zoomTo(level, x, y) {
        if (!ready || done || drag.active) return;
        const restX = across.to - across.value, restY = down.to - down.value;
        const atX = bound(across.value - hold.x / zoom, span.width, zoom), atY = bound(down.value - hold.y / zoom, span.height, zoom);
        hold = Qt.point(x, y);
        across.snap(atX + x / zoom);
        down.snap(atY + y / zoom);
        if (Math.abs(restX) > 0.05) across.to = across.value + restX;
        if (Math.abs(restY) > 0.05) down.to = down.value + restY;
        near.to = clamp(level, 0, most);
    }
    function zoomBy(by, x, y) { zoomTo(near.to + by, x, y); }
    function fit() { if (!ready || done) return; zoomTo(0, 0, 0); across.to = 0; down.to = 0; }
    // By points on screen. False at the picture's edge.
    function pan(x, y) {
        if (!ready || done) return false;
        const z = Math.pow(2, near.to);
        const wasX = bound(across.to - hold.x / z, span.width, z), wasY = bound(down.to - hold.y / z, span.height, z);
        const toX = bound(wasX + x / z, span.width, z), toY = bound(wasY + y / z, span.height, z);
        across.to = toX + hold.x / z;
        down.to = toY + hold.y / z;
        return Math.abs(toX - wasX) + Math.abs(toY - wasY) > 0.01;
    }
    // Past the edge it gives less and less.
    function give(far) { return (far < 0 ? -1 : 1) * hole * (1 - 1 / (0.55 * Math.abs(far) / hole + 1)); }
    function given(seen) { return (seen < 0 ? -1 : 1) * hole / 0.55 * (1 / (1 - Math.min(0.9, Math.abs(seen) / hole)) - 1); }

    Spring { id: near; to: 0; response: App.reduced ? 0.09 : pinch.active ? 0.12 : 0.34; damping: 1; near: 0.0004 }
    Spring { id: across; to: 0; response: App.reduced ? 0.09 : 0.42; damping: 1; near: 0.03 }
    Spring { id: down; to: 0; response: App.reduced ? 0.09 : 0.42; damping: 1; near: 0.03 }
    Spring { id: pullX; to: 0; response: App.reduced ? 0.09 : 0.42; damping: 0.86; near: 0.05 }
    Spring { id: pullY; to: 0; response: App.reduced ? 0.09 : 0.42; damping: 0.86; near: 0.05 }

    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()
    Keys.onPressed: e => {
        if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal || e.key === Qt.Key_PageDown) zoomBy(0.3, 0, 0);
        else if (e.key === Qt.Key_Minus || e.key === Qt.Key_PageUp) zoomBy(-0.3, 0, 0);
        else if (e.key === Qt.Key_0) fit();
        else return;
        e.accepted = true;
    }

    Swell { id: swell; waits: true; onGone: crop.closed() }
    Behind { id: behind; page: Nav.page }
    Shield {} // a press beside it would throw away what was just set
    Rectangle { anchors.fill: parent; color: "black"; opacity: (behind.clear ? 0.42 : 0.6) * swell.shown }
    Item {
        anchors.centerIn: parent
        width: 860
        height: 24 + view.height + 24 + scale_.height + 28 + 80 + 40
        opacity: swell.shown
        scale: swell.grow
        Sheet { anchors.fill: parent; behind: behind }

        Item {
            id: view
            x: 24; y: 24
            width: parent.width - 48
            height: 600
            activeFocusOnTab: true
            enabled: !crop.done
            Accessible.role: Accessible.Graphic
            Accessible.name: "Your picture. The arrows move it."
            Accessible.focusable: true
            // The arrows move it as far as it goes. From there Down goes on to the buttons.
            Keys.onLeftPressed: crop.pan(-48, 0)
            Keys.onRightPressed: crop.pan(48, 0)
            Keys.onUpPressed: crop.pan(0, -48)
            Keys.onDownPressed: e => { if (!crop.pan(0, 48)) { if (!e.isAutoRepeat) (slider.enabled ? slider : use).forceActiveFocus(Qt.OtherFocusReason); } }
            Keys.onReturnPressed: use.forceActiveFocus(Qt.OtherFocusReason)
            Keys.onEnterPressed: use.forceActiveFocus(Qt.OtherFocusReason)

            Image { id: art; visible: false; source: Profile.original; asynchronous: true; mipmap: true }
            Spring { id: come; to: crop.ready ? 1 : 0; response: App.reduced ? 0.09 : 0.36; damping: 1 }
            // While it is moved, more of what is left out can be seen.
            Spring { id: lighter; to: drag.active || pinch.active || view.activeFocus && !App.mouse ? 1 : 0; response: App.reduced ? 0.09 : 0.36; damping: 1 }
            ShaderEffect {
                anchors.fill: parent
                readonly property var picture: art
                readonly property real radius: 26
                readonly property real hole: crop.hole / 2
                readonly property real zoom: crop.zoom
                readonly property real dim: 0.74 - 0.22 * lighter.value
                readonly property real there: Math.max(0, Math.min(1, come.value))
                readonly property size size: Qt.size(width, height)
                readonly property size span: crop.span
                readonly property point middle: Qt.point(crop.x_, crop.y_)
                readonly property color disc: "#2b2b2e"
                fragmentShader: "qrc:/shaders/crop.frag.qsb"
            }

            function spot(p) { return Qt.point(p.x - width / 2, p.y - height / 2); }
            HoverHandler { cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor }
            DragHandler {
                id: drag
                target: null
                dragThreshold: 2
                enabled: crop.ready
                property point grip          // where the pointer took hold
                property point from          // and what was in the middle then, also past the edge
                readonly property point at: centroid.position
                property point speed: Qt.point(0, 0)
                property real last: 0
                onActiveChanged: {
                    if (active) {
                        const z = crop.zoom;
                        near.snap(near.value);
                        from = Qt.point(crop.x_ + (crop.given(pullX.value) - pullX.value) / z, crop.y_ + (crop.given(pullY.value) - pullY.value) / z);
                        crop.hold = Qt.point(0, 0);
                        grip = at;
                        follow();
                    } else {
                        // Let go of on the move, it runs on a little.
                        const z = crop.zoom;
                        if (Date.now() - last > 60) speed = Qt.point(0, 0);
                        across.to = crop.bound(across.value - speed.x * 0.16 / z, crop.span.width, z);
                        down.to = crop.bound(down.value - speed.y * 0.16 / z, crop.span.height, z);
                        pullX.to = 0;
                        pullY.to = 0;
                    }
                }
                onAtChanged: if (active) follow()
                function follow() {
                    const z = crop.zoom, x = from.x - (at.x - grip.x) / z, y = from.y - (at.y - grip.y) / z;
                    const heldX = crop.bound(x, crop.span.width, z), heldY = crop.bound(y, crop.span.height, z);
                    across.snap(heldX);
                    down.snap(heldY);
                    pullX.snap(crop.give((x - heldX) * z));
                    pullY.snap(crop.give((y - heldY) * z));
                    speed = Qt.point(centroid.velocity.x / Theme.unit, centroid.velocity.y / Theme.unit);
                    last = Date.now();
                }
            }
            PinchHandler {
                id: pinch
                target: null
                enabled: crop.ready
                onScaleChanged: by => { const p = view.spot(centroid.position); if (by > 0) crop.zoomBy(Math.log2(by), p.x, p.y); }
            }
            WheelHandler {
                enabled: crop.ready
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: e => {
                    const p = view.spot(Qt.point(e.x, e.y));
                    crop.zoomBy(e.pixelDelta.y !== 0 ? e.pixelDelta.y / 260 : e.angleDelta.y / 120 * 0.26, p.x, p.y);
                }
            }
            TapHandler {
                enabled: crop.ready
                onTapped: view.forceActiveFocus(Qt.MouseFocusReason)
                // All of it again, or if that is what there is, closer to what was pressed.
                onDoubleTapped: point => { const p = view.spot(point.position); if (near.to > 0.02) crop.fit(); else crop.zoomTo(1, p.x, p.y); }
            }
        }

        Item {
            id: scale_
            anchors.horizontalCenter: parent.horizontalCenter
            y: view.y + view.height + 24
            width: 560
            height: 64
            Icon { anchors.right: slider.left; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter; name: "minus"; size: 26; color: Theme.secondary }
            Icon { anchors.left: slider.right; anchors.leftMargin: 20; anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 26; color: Theme.secondary }
            Slide {
                id: slider
                anchors.fill: parent
                label: "Zoom"
                enabled: crop.most > 0 && !crop.done
                opacity: enabled || crop.done ? 1 : 0.38
                under: behind.clear ?? behind
                from: 0
                to: 100
                step: 2
                value: crop.most > 0 ? near.to / crop.most * 100 : 0
                onMoved: v => crop.zoomTo(v / 100 * crop.most, 0, 0)
                Keys.onUpPressed: view.forceActiveFocus(Qt.OtherFocusReason)
                Keys.onDownPressed: use.forceActiveFocus(Qt.OtherFocusReason)
            }
        }

        Row {
            id: buttons
            spacing: 20
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 40
            Action { under: behind.clear; over: behind.frost; text: "Cancel"; minimum: 264; height: 80; onClicked: crop.leave() }
            Action { id: use; under: behind.clear; over: behind.frost; text: "Use Picture"; minimum: 264; height: 80; enabled: crop.ready; onClicked: { if (crop.done) return; Profile.take(crop.cut()); crop.leave(); } }
        }
    }
}
