import QtQuick
import Kumori

// A row in Settings: a title, what it is set to, and glass that turns white under focus.
Press {
    id: entry
    property string icon
    property string value
    property string detail
    property string note          // beside a choice: why it can't be had, or a word about it
    property bool chevron: false
    property bool checked: false
    property bool choice: false
    property bool mono: false
    property int order: 0         // rows arrive one after another
    default property alias extra: more.data
    readonly property real amount: platter.amount
    readonly property color ink: Theme.mix(Theme.primary, Theme.ink, amount)
    readonly property color inkSoft: Theme.mix(Theme.tertiary, Theme.inkSecondary, amount)
    readonly property color inkFaint: Theme.mix(Theme.tertiary, Theme.inkTertiary, amount)

    label: title.text + (value ? ", " + value : "") + (detail ? ", " + detail : "")
    property alias title: title.text
    width: parent ? parent.width : 0
    height: Math.max(80, line.height + 28 + (more.height > 0 ? more.height + 14 : 0))
    z: lit ? 1 : 0
    opacity: Math.max(0.02, come.value) * (enabled ? 1 : 0.38)
    scale: App.reduced ? 1 : 1 + 0.018 * lift.value - 0.014 * push.value
    transform: Translate { y: (1 - come.value) * 14 }

    Spring { id: come; to: 0; response: App.reduced ? 0.09 : 0.62; damping: 1 }
    Timer { interval: App.reduced ? 1 : 100 + 45 * Math.min(entry.order, 10); running: true; onTriggered: come.to = 1 }
    Spring { id: lift; to: entry.lit ? 1 : 0; response: 0.44; damping: 0.84 }
    Spring { id: push; to: entry.pressed && entry.lit ? 1 : 0; response: 0.2; damping: 1 }

    Rectangle {
        anchors.fill: parent
        radius: 18
        color: "#12ffffff"
        gradient: Gradient {
            GradientStop { position: 0; color: "#1effffff" }
            GradientStop { position: 0.6; color: "#12ffffff" }
        }
    }
    Platter { id: platter; on: entry.lit; radius: 18 }

    Item {
        id: line
        x: 28
        y: more.height > 0 ? 14 : (entry.height - height) / 2
        width: parent.width - 56
        height: Math.max(names.height, 52)
        Icon {
            id: symbol
            visible: name !== ""
            name: entry.icon
            size: 34
            color: entry.ink
            anchors.verticalCenter: parent.verticalCenter
        }
        Column {
            id: names
            x: entry.icon ? 60 : 0
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - x - ending.width - 24)
            spacing: 2
            Words { id: title; width: parent.width; color: entry.ink; weight: entry.lit ? Font.DemiBold : Font.Medium }
            Words { visible: text !== ""; width: parent.width; text: entry.detail; size: Theme.detail; color: entry.inkSoft }
        }
        Row {
            id: ending
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 18
            Words {
                visible: text !== ""
                width: Math.min(implicitWidth, line.width * 0.6)
                text: entry.value
                color: entry.inkSoft
                elide: Text.ElideMiddle
                font.features: ({ "tnum": 1 })
                anchors.verticalCenter: parent.verticalCenter
            }
            Words { visible: text !== ""; text: entry.note; size: Theme.caption; color: entry.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            Icon { visible: entry.chevron; name: "caret-right"; size: 26; color: entry.inkFaint; anchors.verticalCenter: parent.verticalCenter }
            Icon { visible: entry.choice; name: "check"; size: 30; color: entry.ink; opacity: entry.checked ? 1 : 0; anchors.verticalCenter: parent.verticalCenter }
        }
    }
    Item { id: more; x: 28; width: parent.width - 56; anchors.top: line.bottom; anchors.topMargin: 10; height: childrenRect.height }
}
