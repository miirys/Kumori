pragma Singleton
import QtQuick
import Kumori

// Where the player is: which layer has the keys, the open game's page, and small things the
// screens share.
QtObject {
    id: nav

    // The layer on top. Arrows stay inside it, and closing it hands focus back.
    property Item scope: null
    property var layers: []

    // The column focus is in, so Up and Down go straight up and down.
    property real column: -1
    // The page is being scrolled, so what passes under a resting pointer stays shut.
    property bool scrolling: false

    // The tile a game's page came from. It stays open underneath until focus is back on it.
    property string held: ""
    property var tiles: ({})
    property GameMotion motion: null
    // What tiles measure themselves against, and the game the background shows.
    property Item scopeRoot: null
    property Item page: null  // all of what is on the stage, without the dialogs over it
    property var backdrop: null
    property var ground: null // a small copy of the background, for the glass that lies on it
    property var banner: null // Home's: where its words are, for the page that grows out of them
    property string looked: "" // the tile that is open now
    property bool resting: false // a game covers all of it, which needs the memory more
    property bool opening: false // the opening is over the page, which holds still until it has gone

    property var glint: null  // where the light on an edge is, or was last, for the next one to take it from there
    // Lights just let go of. They go on a little once it is known what has the highlight next. One whose
    // page is taken down before that is no longer in here, as it could not answer.
    property var parting: []
    function parted(gleam) { parting.push(gleam); Qt.callLater(part); }
    function part() { const all = parting; parting = []; for (const gleam of all) gleam.part(); }

    property Item glide: null // the list whose highlight the pointer has, for the next one to take it over

    signal openGame(var game, string source)
    signal goTo(string place)
    signal ask(string game, var then) // "End this game?"
    signal say(string text)

    function push(layer) {
        if (scope === layer) return;
        // One that was still leaving and is needed again comes on top of what opened after it.
        const at = layers.findIndex(l => l.layer === layer);
        if (at >= 0) {
            const above = layers[at + 1];
            above.below = layers[at].below;
            above.back = layers[at].back;
            layers.splice(at, 1);
        }
        const w = layer.Window.window;
        layers.push({ layer: layer, back: w ? w.activeFocusItem : null, below: scope });
        scope = layer;
    }
    function pop(layer, back) {
        for (let i = layers.length - 1; i >= 0; --i) {
            if (layers[i].layer !== layer) continue;
            const was = layers[i];
            if (back && back.visible && back.enabled) was.back = back;
            const top = i === layers.length - 1;
            layers.splice(i, 1);
            if (!top) {
                layers[i].below = was.below;
                layers[i].back = was.back;
                return;
            }
            scope = was.below;
            if (was.back && was.back.visible) was.back.forceActiveFocus(Qt.OtherFocusReason);
            else if (scope) App.enter(scope);
            return;
        }
    }

    // Takes away a layer together with whatever is still open on top of it.
    function popFrom(layer) {
        const at = layers.findIndex(l => l.layer === layer);
        if (at < 0) return;
        const was = layers[at];
        layers = layers.slice(0, at);
        scope = was.below;
        if (was.back && was.back.visible) was.back.forceActiveFocus(Qt.OtherFocusReason);
        else if (scope) App.enter(scope);
    }

    // A tile's frame on the stage as it is drawn, or null.
    function tile(source) {
        const t = tiles[source];
        return t ? t.frame() : null;
    }
}
