import QtQuick
import Kumori

// Two minutes before the idle timer ends a session: what will happen, when, and how to stop it.
Glass {
    id: warning
    readonly property int seconds: Math.max(0, Math.ceil(App.player.idleLeft))
    tint: 0.86
    radius: 36
    width: row.width + 80
    height: row.height + 56
    Accessible.role: Accessible.AlertMessage
    Accessible.name: "Still playing? Press any key to keep playing"
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 28
        Icon { name: "hourglass"; size: 44; anchors.verticalCenter: parent.verticalCenter }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Words { text: "Still playing?"; size: Theme.callout; weight: Font.DemiBold }
            Words { text: App.pad ? "Press any button to keep playing" : "Press any key to keep playing"; size: Theme.caption; color: Theme.secondary }
        }
        Words { anchors.verticalCenter: parent.verticalCenter; width: 130; horizontalAlignment: Text.AlignRight; text: Math.floor(warning.seconds / 60) + ":" + String(warning.seconds % 60).padStart(2, "0"); size: 54; weight: Font.Bold; font.features: ({ "tnum": 1 }) }
    }
}
