import QtQuick
import Kumori

PanePage {
    id: page
    title: "Input test"
    property real leaving: 0
    readonly property bool watching: current && host.current && visible && App.pads.count > 0
    onWatchingChanged: {
        App.pads.watch(watching);
        if (!watching) App.pads.testing = false;
    }
    Connections {
        target: App.pads
        function onLeaving(part) { page.leaving = part; }
    }
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state !== Qt.ApplicationActive) App.pads.testing = false; }
    }

    Group {
        title: picture.device?.name ?? ""
        Entry {
            visible: !App.pads.count
            title: "No controller connected"
            detail: "Reconnect to continue testing"
            told: true
        }
        Entry {
            visible: App.pads.count > 0
            title: App.pads.testing ? "End test" : "Start test"
            readonly property string backButton: picture.sony ? "Circle" : picture.nintendo ? "A" : "B"
            detail: App.pads.testing ? "Hold " + backButton + " for a second to end the test" : "Try the controls without moving through menus"
            icon: App.pads.testing ? "stop" : "play"
            onClicked: {
                keyed = false; // The test takes the release of the button that started it.
                App.pads.testing = !App.pads.testing;
            }
            Rectangle {
                visible: App.pads.testing && page.leaving > 0
                height: 6
                color: Theme.primary
                width: parent.width * page.leaving
                radius: 3
            }
        }
        InputPicture {
            id: picture
            visible: App.pads.count > 0
        }
    }
}
