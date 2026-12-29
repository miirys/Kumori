import QtQuick
import Kumori

// What is asked or told, over what can be done about it: a small pane of glass whose foot is filled by
// buttons of one size, two side by side, the way back on the left. An odd one lies across, above them.
// A page's own news is as round as they are; one that comes up over something else is squarer and roomier.
Item {
    id: question
    property var behind          // a Behind
    property string icon
    property string above        // whose news it is
    property string title
    property string message
    property var choices: []     // what, text; lit: what it says under focus; danger: its words turn red under focus
    property string first        // the one that has the focus
    property bool large: false   // a page's own news, and not asked over something else
    property real value: 1       // of a Swell
    signal chosen(string what)

    readonly property real inset: large ? 36 : 44 // round the buttons
    readonly property real gap: large ? 14 : 20
    readonly property real tall: large ? 80 : 70
    readonly property real foot: large ? 50 : 48 // from the words to the buttons
    readonly property real half: (width - 2 * inset - gap) / 2
    readonly property int odd: choices.length % 2
    readonly property int lines: Math.ceil(choices.length / 2)
    readonly property real shown: Math.max(0, Math.min(1, value))
    // It is glass from its first moment, and only then says something: the picture under it never shows
    // sharp behind words. On the way out the words go first.
    readonly property real body: App.reduced ? shown : Math.min(1, 3 * shown)
    readonly property real said: App.reduced ? shown : Math.max(0, 1.4 * shown - 0.4)

    width: large ? 932 : 720
    height: words.y + words.height + foot + lines * (tall + gap) - gap + inset
    scale: App.reduced ? 1 : 0.86 + 0.14 * value
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title + (message ? " " + message : "")

    function enter() {
        for (let i = 0; i < rows.count; ++i) if (rows.itemAt(i)?.what === first) { rows.itemAt(i).forceActiveFocus(Qt.OtherFocusReason); return; }
    }

    Sheet { anchors.fill: parent; opacity: question.body; behind: question.behind; radius: question.large ? question.inset + question.tall / 2 : 40; tint: 0.36 }
    Column {
        id: words
        x: question.inset + (question.large ? 24 : 12)
        y: question.large ? 48 : question.icon ? 38 : 56
        width: parent.width - 2 * x
        opacity: question.said
        Icon { visible: name !== ""; name: question.icon; size: question.large ? 72 : 52; anchors.horizontalCenter: parent.horizontalCenter }
        Words { visible: text !== ""; width: parent.width; topPadding: question.large ? 22 : 14; text: question.above; size: question.large ? Theme.callout - 2 : Theme.caption; weight: Font.DemiBold; color: Theme.secondary; horizontalAlignment: Text.AlignHCenter }
        Even { topPadding: question.above ? question.large ? 6 : 2 : question.icon ? 14 : 0; text: question.title; size: question.large ? Theme.heading : Theme.shelf; weight: Font.Bold; maximumLineCount: 4; Accessible.role: Accessible.Heading }
        Even { visible: text !== ""; topPadding: question.large ? 12 : 10; text: question.message; size: question.large ? Theme.body : Theme.body - 2; color: Theme.secondary; lineHeight: 1.08 }
    }
    Item {
        x: question.inset
        y: words.y + words.height + question.foot
        opacity: question.said
        Repeater {
            id: rows
            model: question.choices.length
            Action {
                required property int index
                readonly property var choice: question.choices[index] ?? ({ what: "", text: "" })
                readonly property string what: choice.what
                readonly property bool alone: question.odd && index === 0
                readonly property int place: index + question.odd // counted as if the odd one were two
                x: !alone && place % 2 ? question.half + question.gap : 0
                y: Math.floor(place / 2) * (question.tall + question.gap)
                width: alone ? question.width - 2 * question.inset : question.half
                height: question.tall
                rounding: question.large ? height / 2 : 22
                under: question.behind?.clear ?? null
                over: question.behind?.frost ?? null
                text: choice.text
                litText: choice.lit ?? ""
                danger: choice.danger === true
                onClicked: question.chosen(what)
            }
        }
    }
    // Lines of about one length, never a last one of a single word.
    component Even: Words {
        anchors.horizontalCenter: parent.horizontalCenter
        width: implicitWidth <= words.width ? words.width : Math.min(words.width, 1.12 * implicitWidth / Math.ceil(implicitWidth / words.width))
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
    }
}
