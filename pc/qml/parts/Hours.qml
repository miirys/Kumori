import QtQuick
import Kumori

// What is left of the month's play time: the hours, what they are out of, and a bar of the same.
// Without a whole to measure against there is only the first of these.
Column {
    id: hours
    property bool run: true // the bar may fill
    readonly property bool measured: App.model.hoursShare >= 0
    readonly property bool scarce: measured && App.model.hoursShare < 0.1
    visible: App.model.hoursLeft !== ""
    height: visible ? implicitHeight : 0
    spacing: 10
    Accessible.role: Accessible.StaticText
    Accessible.name: App.model.hoursLeft + " " + App.model.hoursWhole
    Item {
        width: parent.width
        height: rest.height
        Words { id: rest; text: App.model.hoursLeft; size: 21; weight: Font.DemiBold; color: hours.scarce ? "#ffc74d" : Theme.primary; font.features: ({ "tnum": 1 }); Accessible.ignored: true }
        Words { anchors.right: parent.right; anchors.baseline: rest.baseline; text: App.model.hoursWhole; size: 19; color: Theme.tertiary; font.features: ({ "tnum": 1 }); Accessible.ignored: true }
    }
    Rectangle {
        visible: hours.measured
        width: parent.width
        height: 8
        radius: 4
        color: "#1fffffff"
        Rectangle {
            width: Math.max(8, parent.width * Math.max(0, Math.min(1, full.value)))
            height: 8
            radius: 4
            color: hours.scarce ? "#ffc74d" : "#d6d6d6"
            Spring { id: full; to: hours.run || App.reduced ? Math.max(0, App.model.hoursShare) : 0; response: App.reduced ? 0.09 : 0.8; damping: 1 }
        }
    }
}
