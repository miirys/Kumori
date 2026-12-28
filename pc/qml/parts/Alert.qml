import QtQuick
import Kumori

// A question or a piece of news, on a narrow panel of glass: what it is about, a line more, and what can
// be done, as capsules of one size. Two stand side by side where their words fit, the way on at the end.
// More, or longer ones, are stacked with it at the top. Its corners run round those of its buttons.
Item {
    id: alert
    property var behind          // a Behind
    property string above        // whose news it is
    property string title
    property string message
    property var choices: []     // what, text, danger; the way on first, the way back last
    property string first        // the one that has the focus
    signal chosen(string what)

    readonly property real inset: 24
    readonly property real gap: 16
    readonly property real tall: 80
    readonly property real half: (width - 2 * inset - gap) / 2
    readonly property bool stacked: choices.length > 2 || choices.some(c => letters.advanceWidth(c.text) + 48 > half)
    width: 560
    height: words.y + words.height + 36 + buttons.height + inset
    Accessible.role: Accessible.AlertMessage
    Accessible.name: title + (message ? ". " + message : "")

    function enter() {
        for (let i = 0; i < rows.count; ++i) if (rows.itemAt(i)?.what === first) { rows.itemAt(i).forceActiveFocus(Qt.OtherFocusReason); return; }
    }
    FontMetrics { id: letters; font.family: "Kumori Text"; font.pixelSize: Theme.body; font.weight: Font.DemiBold }

    Sheet { anchors.fill: parent; behind: alert.behind; radius: alert.inset + alert.tall / 2 }
    Column {
        id: words
        x: 42
        y: 38
        width: parent.width - 2 * x
        spacing: 10
        Words { visible: text !== ""; width: parent.width; text: alert.above; size: Theme.detail; weight: Font.DemiBold; color: Theme.secondary }
        Words { width: parent.width; text: alert.title; size: Theme.callout; weight: Font.Bold; wrapMode: Text.WordWrap; maximumLineCount: 5; Accessible.role: Accessible.Heading }
        Words { visible: text !== ""; width: parent.width; text: alert.message; size: 27; color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.06 }
    }
    Item {
        id: buttons
        x: alert.inset
        y: words.y + words.height + 36
        width: parent.width - 2 * alert.inset
        height: alert.stacked ? alert.choices.length * (alert.tall + 12) - 12 : alert.tall
        Repeater {
            id: rows
            model: alert.choices.length
            Action {
                required property int index
                readonly property var choice: alert.choices[index] ?? ({ what: "", text: "" })
                readonly property string what: choice.what
                x: alert.stacked ? 0 : (alert.choices.length - 1 - index) * (alert.half + alert.gap)
                y: alert.stacked ? index * (alert.tall + 12) : 0
                width: alert.stacked || alert.choices.length < 2 ? buttons.width : alert.half
                height: alert.tall
                under: alert.behind?.clear ?? null
                over: alert.behind?.frost ?? null
                text: choice.text
                danger: choice.danger === true
                warns: danger
                onClicked: alert.chosen(what)
            }
        }
    }
}
