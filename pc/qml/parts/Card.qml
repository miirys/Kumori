import QtQuick
import QtQuick.Effects
import Kumori

// A game: a poster at rest that opens sideways into its wide art, with its name and a few lines,
// when it is pointed at or focused. Everything follows one spring, so closing is opening run
// backwards and it can turn round at any point.
Press {
    id: card

    property var game
    property string source      // names the tile, for its page to grow out of and go back into
    property real posterWidth: 220
    property real posterHeight: 330
    property real openWidth: 587
    property bool showsOnBackdrop: true
    readonly property bool held: Nav.held === source && !returned
    property bool returned: false
    property bool over: false // the pointer has rested here
    readonly property bool open: held || (App.mouse ? over : activeFocus)
    property bool warm: false
    readonly property real p: Math.max(0, Math.min(1, spring.value))
    readonly property bool running: App.model.running.length > 0 && App.model.isRunning(game)

    label: [game.title, running ? "Still running" : game.line].filter(s => s).join(", ")
    followsPointer: false
    reach: 18 // half the gap, so that a row has no dead places
    width: posterWidth + (openWidth - posterWidth) * spring.value
    height: posterHeight
    z: p > 0.001 ? 1 + p : lift.value > 0.001 ? 1 : 0

    signal opened()
    signal closed()

    function frame() {
        // As it is once open, whatever it is doing now.
        const o = mapToItem(Nav.scopeRoot, 0, 0);
        const k = App.reduced ? 1 : 1.04;
        return Qt.rect(o.x + scaler.origin.x * (scaler.xScale - 1), o.y + height * scaler.yScale / 2 - height * k / 2, openWidth * k, height * k);
    }

    // Its page has closed. With the pointer still on it, the card stays as it is.
    function back() { if (App.mouse) over = App.pointsAt(card); }

    onOpenChanged: {
        if (open) {
            warm = true;
            opened(); // before the last one hears of it, so that its row does not settle first
            if (showsOnBackdrop) { Nav.backdrop = game; Nav.looked = source; }
        } else {
            if (Nav.looked === source) Nav.looked = "";
            closed();
        }
    }
    onActiveFocusChanged: if (activeFocus && Nav.held === source) { back(); returned = true; }
    Connections {
        target: Nav
        function onHeldChanged() {
            if (Nav.held !== card.source) card.returned = false;
        }
    }
    Component.onCompleted: { Nav.tiles[source] = card; if (open) { warm = true; spring.snap(1); } }
    Component.onDestruction: { if (Nav.tiles[source] === card) delete Nav.tiles[source]; if (Nav.looked === source) Nav.looked = ""; }
    onClicked: Nav.openGame(game, source)

    // The card under the pointer lifts at once, however fast the pointer goes, and opens as soon
    // as it slows down. A page or a row that carries a card under a pointer lying still does
    // neither.
    property bool reached: false // the pointer came here, rather than the card to it
    onPointedAtChanged: reached = pointedAt && App.moving
    readonly property bool aimed: pointedAt && !Nav.scrolling && (reached || App.moving)
    readonly property bool wanted: aimed && !App.rushing
    onWantedChanged: if (wanted) { reached = true; leave.stop(); take(); }
    onHoveredChanged: { if (hovered) leave.stop(); else leave.restart(); }
    function take() {
        over = true;
        forceActiveFocus(Qt.MouseFocusReason);
    }
    // It stays open while the pointer rushes on, so that it closes together with the next one
    // opening and not before.
    Timer { id: leave; interval: 110; repeat: true; onTriggered: if (!App.rushing) { stop(); card.over = false; } }
    // The one before closes in the same moment the next one opens, so together they take up as
    // much room as before and the rest of the row stands still.
    Connections {
        target: Nav
        enabled: card.over
        function onLookedChanged() { if (Nav.looked !== "" && Nav.looked !== card.source) { leave.stop(); card.over = false; } }
    }
    // A press before it has opened goes straight in.
    onPressedChanged: if (pressed && hovered) { over = true; forceActiveFocus(Qt.MouseFocusReason); }

    Spring { id: spring; to: card.open ? 1 : 0; response: App.reduced ? 0.09 : 0.4; damping: 1 }
    Spring { id: lift; to: card.aimed || card.open ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.12 : 0.36; damping: 1 }
    Spring { id: dip; to: card.pressed ? 1 : 0; response: 0.2; damping: 1 }

    // ---- Under a game's page ----
    readonly property bool mine: Nav.motion && Nav.motion.source === source
    readonly property real aside: {
        const m = Nav.motion;
        if (App.reduced || !m || !m.artVisible || m.sinks || mine || !shelfHolds) return 0;
        const right = index > shelfHeld;
        const d = Math.abs(index - shelfHeld);
        return (right ? 70 : -70) * Math.max(0, Math.min(1, m.grow)) * Math.max(0, Math.min(1, m.presence)) / Math.max(1, d * 0.7);
    }
    property int index: 0
    property int shelfHeld: -1
    readonly property bool shelfHolds: shelfHeld >= 0
    opacity: mine && !App.reduced && Nav.motion.hidesTile ? 0 : 1

    // While the page's picture dissolves into this tile, the tile is drawn where the picture is.
    readonly property bool rides: mine && !App.reduced && Nav.motion.artVisible && !Nav.motion.sinks && Nav.motion.cover < 1
    transform: [
        Scale {
            id: scaler
            // From the middle while it is a poster, and from the left as it opens to the right.
            origin.x: card.posterWidth / 2 * (1 - card.p)
            origin.y: card.height / 2
            xScale: (App.reduced ? 1 : 1 + 0.04 * Math.max(lift.value, spring.value)) * (card.mine ? 1 + 0.1 * Nav.motion.tileCatch : 1)
            yScale: xScale
        },
        Scale {
            origin.x: card.width / 2
            origin.y: card.height / 2
            xScale: card.rides ? 1 + Nav.motion.grow * (Theme.w / Math.max(1, card.openWidth * 1.04) - 1) : 1
            yScale: xScale
        },
        Translate {
            x: card.aside + (card.rides ? Nav.motion.grow * (Theme.w / 2 - Nav.motion.origin.x - Nav.motion.origin.width / 2) : 0)
            y: card.rides ? Nav.motion.grow * (Theme.h / 2 - Nav.motion.origin.y - Nav.motion.origin.height / 2) : 0
        }
    ]

    RectangularShadow {
        anchors.fill: parent
        radius: Theme.artRadius
        blur: 60
        offset.y: 18
        readonly property real depth: Math.max(card.p, 0.7 * lift.value)
        color: Qt.rgba(0, 0, 0, 0.55 * depth)
        visible: depth > 0.01
    }

    // The poster dissolves into the wide picture lying whole underneath it, so the card is never
    // see-through and never without a picture.
    property real wideReady: 0
    Behavior on wideReady { NumberAnimation { duration: App.reduced ? 90 : 250; easing.type: Easing.InOutQuad } }
    ShaderEffect {
        id: picture
        anchors.fill: parent
        opacity: 1 - 0.14 * dip.value
        fragmentShader: "qrc:/shaders/art.frag.qsb"
        readonly property color empty: Theme.placeholder
        readonly property size size: Qt.size(width, height)
        readonly property real radius: Theme.artRadius
        readonly property variant under: wide
        readonly property variant over: poster
        readonly property real underAspect: card.warm && wide.implicitHeight > 0 ? wide.implicitWidth / wide.implicitHeight : 0
        readonly property real overAspect: poster.implicitHeight > 0 ? poster.implicitWidth / poster.implicitHeight : 0
        readonly property real underAmount: card.p > 0.001 ? 1 : 0
        readonly property real overAmount: {
            const t = Math.max(0, Math.min(1, (card.p - 0.12) / 0.5));
            return poster.shown * (1 - card.wideReady * t * t * (3 - 2 * t));
        }
        readonly property real shade: card.p
        readonly property real scrim: 0
        readonly property real dissolve: 0
        readonly property real dim: 0
        readonly property real glow: 0.14 * lift.value * (1 - card.p)
        readonly property point focal: Qt.point(0.5, 0.5)
    }
    Image {
        id: poster
        visible: false
        asynchronous: true
        retainWhileLoading: true
        source: card.game.poster || card.game.card
        sourceSize.width: Math.ceil(card.posterWidth * 1.04 * Theme.density / 60) * 60
        property real shown: 0
        Behavior on shown { enabled: poster.waited; NumberAnimation { duration: App.reduced ? 90 : 180; easing.type: Easing.InOutQuad } }
        property bool waited: false
        onStatusChanged: { if (status === Image.Loading) waited = true; if (status === Image.Ready) shown = 1; }
        Component.onCompleted: if (status === Image.Ready) shown = 1
    }
    Image {
        id: wide
        visible: false
        asynchronous: true
        retainWhileLoading: true
        source: card.warm ? card.game.card : ""
        sourceSize.width: Math.ceil(card.openWidth * 1.04 * Theme.density / 60) * 60
        onStatusChanged: if (status === Image.Ready) card.wideReady = 1
    }
    // With no picture at all the name stands in for it, once it is clear none is coming.
    Words {
        id: stand
        property bool overdue: poster.source == "" || poster.status === Image.Error
        anchors.centerIn: parent
        width: card.posterWidth - 48
        text: card.game.title
        weight: Font.DemiBold
        color: Theme.secondary
        wrapMode: Text.WordWrap
        maximumLineCount: 3
        horizontalAlignment: Text.AlignHCenter
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 18
        opacity: overdue && poster.status !== Image.Ready ? 1 - card.p : 0
        visible: opacity > 0
        Timer { interval: 1500; running: poster.status === Image.Loading; onTriggered: stand.overdue = true }
    }

    // The words come out of a soft blur over the last part, and leave first.
    readonly property real words: Math.max(0, Math.min(1, (p - 0.55) / 0.45))
    Loader {
        active: card.warm
        anchors.fill: parent
        visible: card.words > 0.001
        opacity: card.words
        clip: card.words < 0.999
        layer.enabled: visible && card.words < 0.99 && App.rich && !App.reduced
        layer.textureSize: Theme.pixels(width * 1.04, height * 1.04)
        layer.effect: MultiEffect { blurEnabled: true; blurMax: 24; blur: (1 - card.words) }
        sourceComponent: Item {
            Column {
                x: 30
                width: card.openWidth * 0.7
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 26
                spacing: 4
                Words { width: parent.width; text: card.game.title; size: Theme.heading; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 38 }
                Words {
                    width: parent.width
                    text: card.running ? "Still running" : card.game.line
                    visible: text !== ""
                    size: Theme.detail
                    weight: Font.DemiBold
                    color: card.running ? Theme.primary : Theme.secondary
                }
                Item { width: 1; height: 4; visible: lines.visible }
                Words {
                    id: lines
                    width: parent.width
                    text: card.game.summary
                    visible: text !== ""
                    size: Theme.detail
                    color: Theme.secondary
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    lineHeight: 1.12
                }
            }
        }
    }
}
