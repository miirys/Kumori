import QtQuick
import Kumori

Item {
    id: library
    property bool current: true
    property alias at: view.at
    readonly property var app: App.model
    readonly property bool ready: app.library.count > 0
    function toTop() { view.scrollTo(0); }
    function first() { App.enter(library); }

    Status {
        anchors.centerIn: parent
        visible: !library.ready && library.app.problem !== ""
        kind: "error"
        title: "Couldn\u2019t load your library"
        message: library.app.problem
        Action { text: "Try Again"; icon: "arrow-clockwise"; onClicked: App.model.load() }
    }
    Status {
        anchors.centerIn: parent
        visible: !library.ready && library.app.problem === "" && library.app.loaded
        kind: "empty"
        title: "Your library is empty"
        message: "Connect your game stores in GeForce NOW and your games will show up here."
        Action { text: "Search Games"; icon: "magnifying-glass"; onClicked: Nav.goTo("search") }
        Action { text: "Reload"; icon: "arrow-clockwise"; onClicked: App.model.load() }
    }
    Status {
        anchors.centerIn: parent
        visible: !library.ready && library.app.problem === "" && !library.app.loaded
        title: "Loading your library"
    }
    Page {
        id: view
        anchors.fill: parent
        current: library.current
        visible: library.ready
        topSpace: 164
        Row {
            x: Theme.safeX
            spacing: Theme.medium
            bottomPadding: 12
            Words { id: name; text: "Library"; size: Theme.heading; Accessible.role: Accessible.Heading }
            Words { anchors.baseline: name.baseline; text: library.app.library.count === 1 ? "1 game" : library.app.library.count.toLocaleString(Qt.locale(), "f", 0) + " games"; size: Theme.callout - 2; color: Theme.tertiary }
        }
        GameRows { width: view.width; games: library.app.library; place: "library"; page: view }
    }
}
