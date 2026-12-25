import QtQuick

// Keeps the pointer from anything underneath. Pressing outside a panel says so.
MouseArea {
    signal outside()
    anchors.fill: parent
    hoverEnabled: true
    acceptedButtons: Qt.AllButtons
    onWheel: w => w.accepted = true
    onClicked: outside()
}
