import QtQuick
import QtQuick.Effects
import Kumori

// The picture of a game's page, drawn over the screen it was opened from so that it can grow out
// of a tile there and go back into it.
Item {
    id: stage
    property var game
    property GameMotion motion
    property var tile: motion.origin // where the tile is now, on the way back
    property real shift: 0 // how far Home was scrolled when its banner was opened
    property Item card: null // and the tile itself
    property var lent: null  // with its words, which the page takes along
    property bool fromTile: tile.width > 0 && !motion.sinks

    readonly property real g: motion.grow
    readonly property real g1: Math.max(0, Math.min(1, g))
    // A page that comes and goes in place: the picture covers what is there first, and then come
    // the words. Going, the words leave first. Two pages' words are never seen together.
    readonly property real shown: Math.max(0, Math.min(1, motion.presence / 0.55))
    readonly property real spoken: { const t = Math.max(0, Math.min(1, (motion.presence - 0.45) / 0.55)); return t * t * (3 - 2 * t); }
    readonly property rect at: first ? Qt.rect(0, 0, 1, 1) : fromTile
        ? Qt.rect(mix(tile.x, 0), mix(tile.y, 0), mix(tile.width, width), mix(tile.height, height))
        : Qt.rect(0, 0, width, height)
    // What the first screen's words are drawn at, inside the picture.
    readonly property real k: fromTile ? mix(tile.width / width, 1) : 1
    function mix(a, b) { return a + (b - a) * g; }

    // Drawn once under the opening, a point large, or the first page to open waits for its shader.
    readonly property bool first: !motion.artVisible && Nav.opening
    visible: motion.artVisible || first
    opacity: first ? 1 : motion.sinkOpacity

    Rectangle { anchors.fill: parent; color: "black"; opacity: stage.g1 * stage.shown }

    RectangularShadow {
        x: stage.at.x; y: stage.at.y; width: stage.at.width; height: stage.at.height
        radius: picture.radius
        blur: 60
        offset.y: 30
        color: Qt.rgba(0, 0, 0, 0.5 * (1 - stage.g1) * picture.opacity)
        visible: stage.fromTile && stage.g1 < 0.99
    }
    ShaderEffect {
        id: picture
        x: stage.at.x
        y: stage.at.y
        width: Math.max(1, stage.at.width)
        height: Math.max(1, stage.at.height)
        opacity: stage.first ? 1 : stage.fromTile || stage.motion.sinks ? stage.shown * stage.motion.cover : Math.min(stage.shown, stage.g * 1.5)
        fragmentShader: "qrc:/shaders/page.frag.qsb"
        readonly property size size: Qt.size(width, height)
        // The corners grow with the picture, as if the tile itself came nearer, up to those of a panel. They
        // are let go of only when its sides have all but reached the window's.
        readonly property real radius: {
            if (!stage.fromTile) return 0;
            const size = stage.at.width / stage.tile.width, r = Theme.artRadius * (App.reduced ? 1 : 1.08) * size, most = 52;
            const round = r * most / Math.pow(Math.pow(r, 4) + Math.pow(most, 4), 0.25);
            const left = Math.max(0, 1 - stage.g) * Math.min(stage.width - stage.tile.width, stage.height - stage.tile.height) / 2;
            const t = Math.min(1, left / (1.5 * most));
            return round * t * (2 - t);
        }
        readonly property variant tile: copy
        readonly property variant hero: stage.taken ? large : copy
        readonly property Image copy: middle.status === Image.Ready && middle.source === small.source ? middle : small
        readonly property real tileAspect: copy.implicitHeight > 0 ? copy.implicitWidth / copy.implicitHeight : 0
        readonly property real heroAspect: stage.taken && large.implicitHeight > 0 ? large.implicitWidth / large.implicitHeight : 0
        readonly property real held: stage.fromTile ? Theme.lean + (0.5 - Theme.lean) * stage.g1 : 0.5
        // A screenshot in its place is not what the tile shows, so it comes and goes on the way.
        readonly property real heroAmount: stage.sharp * (stage.stood && stage.fromTile ? eased(stage.g1 / 0.5) : 1)
        function eased(x) { const t = Math.min(1, x); return t * t * (3 - 2 * t); }
        // With only the tile's own copy it goes softly out of focus as it grows, instead of coarse.
        readonly property real blurred: App.rich ? stage.g1 * stage.g1 * (3 - 2 * stage.g1) * stage.vague : 0
        // A tile's art is as bright as it likes, and the page's is held down.
        readonly property real calm: stage.fromTile ? stage.g1 : 1
        readonly property real under: stage.fromTile ? stage.card ? stage.card.p : 1 : -1
        readonly property real grow: stage.g1
        readonly property real dim: 0.62 * Math.max(0, Math.min(1, stage.motion.below)) * stage.g1
        readonly property real scrolled: App.reduced ? 0 : Math.max(0, stage.motion.scroll)
        readonly property real zoom: App.reduced ? 0 : 0.12 * stage.motion.sinkZoom
        readonly property real rise: ((App.reduced ? 0 : 32 * stage.motion.sinkZoom) + 0.22 * scrolled * stage.g1 + (stage.motion.sinks ? stage.shift * (1 - stage.g1) : 0)) / Theme.h
        readonly property real lean: 0.06 * Math.min(1, scrolled / 900)
        // Home's banner is darker than an open page's picture, and it starts out as that.
        readonly property real scrim: stage.motion.sinks ? 1 - stage.g1 : 0
        // Scrolled down there are rows right under Play, which goes past them, so they are covered sooner.
        readonly property real keep: !stage.motion.sinks ? 1 : stage.shift > 1 ? eased(stage.g1 / 0.2) : stage.motion.sinkCover
        readonly property vector4d part: Qt.vector4d(0, 0, 1, 1)

        // As far as it hides what is under it, all of that is not drawn: the page it grows over costs
        // the graphics card as much as this does.
        ShaderEffect {
            readonly property vector4d part: {
                const x = picture.radius > 0 ? 1 / picture.width : 0, y = picture.radius / picture.height;
                return Qt.vector4d(x, y, 1 - 2 * x, (picture.keep < 1 ? Math.max(y, 0.5 - picture.rise) : 1 - y) - y);
            }
            x: part.x * picture.width
            y: part.y * picture.height
            width: part.z * picture.width
            height: part.w * picture.height
            visible: picture.opacity === 1 && stage.opacity === 1 && Nav.page?.opacity === 1 && part.w > 0 && (picture.tileAspect > 0 || picture.heroAspect > 0 && picture.heroAmount === 1)
            blending: false
            fragmentShader: picture.fragmentShader
            readonly property size size: picture.size
            readonly property real radius: picture.radius
            readonly property variant tile: picture.tile
            readonly property variant hero: picture.hero
            readonly property real tileAspect: picture.tileAspect
            readonly property real heroAspect: picture.heroAspect
            readonly property real held: picture.held
            readonly property real heroAmount: picture.heroAmount
            readonly property real blurred: picture.blurred
            readonly property real calm: picture.calm
            readonly property real under: picture.under
            readonly property real grow: picture.grow
            readonly property real dim: picture.dim
            readonly property real zoom: picture.zoom
            readonly property real rise: picture.rise
            readonly property real lean: picture.lean
            readonly property real scrim: picture.scrim
            readonly property real keep: picture.keep
        }
    }
    // The tile's own picture is there from the first frame; the full one covers it when it is in.
    Image {
        id: small
        visible: false
        mipmap: true // as the tile has it: they share one texture
        asynchronous: true
        source: stage.tiled(stage.game)
        sourceSize.width: Theme.wideSource(Theme.artHeight(Theme.w) * 1.022)
    }
    // The same picture with all the dots it came with. It is on disk already, so it is read as soon as the
    // tile is pointed at and is there when the tile sets off.
    Image {
        id: middle
        visible: false
        mipmap: true
        asynchronous: true
        source: stage.tiled(stage.whose)
        sourceSize.width: 1280
        onStatusChanged: if (status === Image.Loading) Artwork.first(source)
    }
    function tiled(of) { return of && of.card ? "image://tile/" + encodeURIComponent(of.card) : ""; }

    // ---- The full picture ----

    // Between pages this one gets the picture of the game being looked at, so that it is there
    // before the click. There is only ever one, and looking elsewhere drops it.
    property var next: null
    readonly property var whose: !motion.artVisible && next ? next : game
    readonly property string wanted: whose ? whose.hero : ""
    // One that fails is asked for once more, and then a screenshot stands in for it.
    property int attempt: 0
    property string failing // what the attempts are for
    readonly property string spare: whose && whose.screenshots.length > 0 ? whose.screenshots[0].replace("w=1280", "w=3840") : ""
    readonly property bool stood: attempt === 2 && failing === wanted
    // The mark at the end is not sent. Without it the failed one is handed out again for as long as
    // something else holds on to it.
    readonly property string address: attempt === 0 || failing !== wanted ? wanted : attempt === 1 ? wanted + "#again" : spare
    function fail() {
        if (large.status !== Image.Error) return;
        if (failing !== wanted) { failing = wanted; attempt = 0; }
        if (attempt === 0) again.restart();
        else if (attempt === 1 && spare !== "") attempt = 2;
        else missed = wanted;
    }
    Timer { id: again; interval: 1000; onTriggered: stage.attempt = 1 }
    function fresh() { again.stop(); attempt = 0; failing = ""; }
    // One that comes in while the page moves is taken at once. Handing one this large to the graphics card
    // may take a frame, and waiting until the page is still kept a coarse one up for most of a second.
    property bool taken: false
    property string missed
    property real sharp: 0
    // With none to come, the small one is as good as it gets.
    property real vague: middle.status === Image.Ready || missed !== "" && missed === wanted ? 0 : 1
    Behavior on vague { enabled: stage.motion.artVisible; NumberAnimation { duration: App.reduced ? 90 : 200; easing.type: Easing.InOutSine } }
    readonly property real fine: taken ? large.implicitWidth : 0 // how many dots across its two pictures have
    readonly property real coarse: picture.copy.implicitWidth
    onWantedChanged: { fresh(); focusing.stop(); taken = false; sharp = 0; warm.on = false; Qt.callLater(take); }
    Component.onCompleted: take()
    function take() {
        if (taken || large.status !== Image.Ready) return;
        taken = true;
        if (motion.artVisible && Math.min(motion.grow, motion.presence) > 0.01) focusing.start();
        else sharp = 1;
    }
    NumberAnimation { id: focusing; target: stage; property: "sharp"; to: 1; duration: App.reduced ? 90 : 200; easing.type: Easing.InOutSine }
    onGameChanged: if (!game) next = null // a stream needs the memory more
    Connections {
        target: stage.motion
        function onStateChanged() {
            if (!stage.motion.artVisible) { stage.take(); return; }
            stage.next = null;
            // Nothing came the last time this page was open. The network may be back.
            if (stage.missed !== "" && stage.missed === stage.wanted && Math.min(stage.motion.grow, stage.motion.presence) <= 0.01) {
                stage.missed = "";
                stage.fresh();
            }
        }
    }
    Image {
        id: large
        visible: false
        mipmap: true
        asynchronous: true
        source: stage.address
        // By its height, since a few of these are far wider than a window and are cut at the sides.
        sourceSize: Qt.size(0, Math.ceil(Theme.h * Theme.density / 90) * 90)
        onStatusChanged: { if (status === Image.Ready) stage.take(); else if (status === Image.Error) Qt.callLater(stage.fail); }
    }
    // Drawn once, a point large and under everything, it is on the graphics card before it is needed.
    Image {
        id: warm
        property bool on: false
        parent: stage.parent
        z: -1
        width: 1; height: 1
        visible: on && !stage.motion.artVisible
        mipmap: true
        asynchronous: true
        source: on ? large.source : ""
        sourceSize: large.sourceSize
    }
    Timer {
        id: ahead
        interval: stage.wanted !== art ? 40 : 140
        repeat: true
        readonly property var game: Nav.backdrop
        readonly property string art: game && game.valid ? game.hero : ""
        onArtChanged: if (running) restart()
        running: art !== "" && art !== stage.missed && !(warm.on && art === stage.wanted) && !stage.motion.artVisible && !App.player.active
        onTriggered: {
            if (Nav.scrolling) return;
            if (stage.wanted !== art) stage.next = game;
            else if (large.status === Image.Ready && App.atRest()) warm.on = true;
        }
    }
}
