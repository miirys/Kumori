import QtQuick
import Kumori

// A button: glass over a picture, and then focus is more light in it. On anything else a lighter
// patch, with a white platter under focus.
Press {
    id: action
    property string text
    property string litText      // what it says while it is lit, if that is something else
    property bool turns: false   // what it says is a choice that changes: the words melt into the next ones, and it grows or shrinks with them
    property bool still: false   // not now: it has come to stand for something else
    property string icon
    property bool danger: false  // its words turn red under focus, and not before
    property bool warns: false   // unless there is nothing else to say so: then they always are
    property bool quiet: false   // its glass stays as it is: all that tells of focus is its words, with a light passing over them
    property bool main: false    // what its page is for
    property var under: null     // the picture it floats over, and another over that
    property var over: null
    property point nudge: Qt.point(0, 0)
    property bool selected: false
    readonly property bool abreast: true // Tab goes on to the one beside it where nothing lies below
    property bool bright: false  // the one thing to do next
    property bool busy: false
    property real textSize: Theme.body
    property real inset: 36
    property bool centred: true
    property real minimum: 0
    property real most: 0.4
    property real rounding: height / 2
    // Over the platter they turn dark all at once, half way: turning as slowly as it comes, they
    // were the same grey as it for a moment.
    readonly property color ink: bright ? Theme.ink : under ? Theme.mix(Theme.primary, danger ? Theme.danger : Theme.primary, warns ? 1 : shine.value) : Theme.mix(Theme.primary, danger ? Theme.dangerInk : Theme.ink, (platter.amount - 0.38) / 0.14)
    readonly property real shines: quiet ? 0 : shine.value // in the glass
    Spring { id: shine; to: action.lit ? 1 : 0; response: App.reduced ? 0.09 : to ? 0.4 : 0.56; damping: 1; near: 0.002 }
    // The words are carried along a hair by the highlight coming in, and swing back.
    Gleam { id: gleam; piece: action; radius: action.rounding; lit: action.lit && !!action.under && !action.quiet; varied: true; main: action.main; steady: action.danger; chosen: action.selected; pressed: action.pressed; onCame: way => sway.push(52 * way) }
    Spring { id: sway; to: 0; response: 0.5; damping: 0.62; near: 0.02 }

    label: litText ? text + ", " + litText : text
    implicitWidth: Math.max(minimum, row.implicitWidth + inset * 2)
    implicitHeight: 72
    width: implicitWidth
    height: implicitHeight
    opacity: enabled ? 1 : 0.38
    z: lit ? 1 : 0

    // On the way out with its page it stays as it was.
    property bool says: false
    onLitChanged: if (enabled) says = lit
    onEnabledChanged: if (enabled) says = lit

    // For one that has a scale of its own to add it to.
    // A wide one grows by no more than a short one does, so it keeps off the edge of what it sits in.
    readonly property real rise: App.reduced || quiet ? 0 : 0.045 * Math.min(1, 260 / width) * (lift.value - push.value)
    scale: 1 + rise
    Spring { id: lift; to: action.lit ? 1 : 0; response: to ? 0.42 : 0.56; damping: to ? 0.7 : 0.94; near: 0.002 }
    Spring { id: push; to: action.pressed && action.lit ? 1 : 0; response: to ? 0.18 : 0.4; damping: to ? 1 : 0.7; near: 0.002 }

    Rectangle { visible: !action.under; anchors.fill: parent; radius: action.rounding; color: action.bright ? "#ebebeb" : action.selected ? "#42ffffff" : "#1affffff" }
    Loader {
        anchors.fill: parent
        active: !!action.under
        sourceComponent: Glass { under: action.under; over: action.over; nudge: action.nudge; radius: action.rounding; tint: action.over && action.over.edge ? 0.5 : 0; open: 0.3; most: action.danger ? action.most - 0.24 * (action.warns ? 1 : action.shines) : action.most; // red words need it darker
            soft: 1.2 - 0.5 * action.shines; sheen: Qt.vector4d(gleam.amount, gleam.head, gleam.run, gleam.lone)
            lift: action.selected ? 0.2 : 0.09; glow: action.shines * (action.danger ? 0.2 : 1); rim: 1 + (action.danger ? 0.5 * action.shines : 0) }
    }
    Platter { id: platter; on: action.lit && !action.under; radius: action.rounding }

    Row {
        id: row
        spacing: 16
        anchors.verticalCenter: parent.verticalCenter
        x: (action.centred ? (parent.width - width) / 2 : action.inset) + sway.value
        Icon {
            name: action.icon
            visible: action.icon !== ""
            size: 34
            color: action.ink
            anchors.verticalCenter: parent.verticalCenter
        }
        Loader {
            active: action.litText !== "" || action.turns
            visible: active
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: Changing { text: action.says && action.litText ? action.litText : action.text; other: action.litText; flows: action.turns; still: action.still; pace: action.turns ? 0.46 : 0.62; size: action.textSize; weight: Font.DemiBold; color: action.ink }
        }
        Words {
            id: words
            visible: action.text !== "" && !action.litText && !action.turns
            text: action.text
            size: action.textSize
            weight: Font.DemiBold
            color: action.ink
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Loader {
        readonly property real round: 14
        x: row.x + words.x - round
        y: row.y + words.y - round
        width: words.width + 2 * round
        height: words.height + 2 * round
        active: action.quiet && shine.value > 0.002
        sourceComponent: ShaderEffect {
            id: ember
            readonly property var source: ShaderEffectSource {
                sourceItem: words
                sourceRect: Qt.rect(-14, -14, words.width + 28, words.height + 28)
                textureSize: Theme.pixels(words.width + 28, words.height + 28)
            }
            readonly property real much: Math.max(0, Math.min(1, shine.value))
            readonly property real light: App.reduced ? 0 : 1
            readonly property size size: Qt.size(width, height)
            property real turn: 0.12
            NumberAnimation on turn { running: !App.reduced; from: 0.12; to: 1.12; duration: 2600; loops: Animation.Infinite }
            fragmentShader: "qrc:/shaders/ember.frag.qsb"
        }
    }
}
