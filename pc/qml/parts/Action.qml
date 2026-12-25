import QtQuick
import Kumori

// A button: quiet glass at rest, a white platter under focus.
Press {
    id: action
    property string text
    property string icon
    property bool danger: false
    property bool selected: false
    property bool busy: false
    property real textSize: Theme.body
    property real inset: 32
    property bool centred: true
    property real minimum: 0
    readonly property color ink: Theme.mix(danger ? Theme.danger : Theme.primary, danger ? Theme.dangerInk : Theme.ink, platter.amount)

    label: text
    implicitWidth: Math.max(minimum, row.implicitWidth + inset * 2)
    implicitHeight: 72
    width: implicitWidth
    height: implicitHeight
    opacity: enabled ? 1 : 0.38
    z: lit ? 1 : 0

    scale: 1 + (App.reduced ? 0 : 0.04 * lift.value - 0.04 * push.value)
    Spring { id: lift; to: action.lit ? 1 : 0; response: 0.44; damping: 0.84 }
    Spring { id: push; to: action.pressed && action.lit ? 1 : 0; response: 0.2; damping: 1 }

    Rectangle {
        anchors.fill: parent
        radius: Theme.buttonRadius
        color: action.selected ? "#4dffffff" : "#1fffffff"
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                GradientStop { position: 0; color: "#14ffffff" }
                GradientStop { position: 0.5; color: "#00ffffff" }
            }
        }
    }
    Platter { id: platter; on: action.lit }

    Row {
        id: row
        spacing: 16
        anchors.verticalCenter: parent.verticalCenter
        x: action.centred ? (parent.width - width) / 2 : action.inset
        Icon {
            name: action.icon
            visible: action.icon !== ""
            size: 34
            color: action.ink
            anchors.verticalCenter: parent.verticalCenter
        }
        Words {
            visible: action.text !== ""
            text: action.text
            size: action.textSize
            weight: Font.DemiBold
            color: action.ink
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
