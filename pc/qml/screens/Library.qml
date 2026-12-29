import QtQuick
import Kumori

Item {
    id: library
    property bool current: true
    property alias at: view.at
    readonly property var app: App.model
    readonly property bool ready: app.library.count > 0
    function toTop() { view.scrollTo(0); }
    function first() { if (!rows.visible || !App.enter(rows)) App.enter(library); }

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
        message: "Connect the stores you buy games from, and the games GeForce NOW can play appear here."
        Action { text: "Connect Stores"; icon: "storefront"; onClicked: Nav.goTo("settings/stores") }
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
        LibraryBar {
            id: filters
            title: "Library"
            all: library.app.library.count
            shown: library.app.shown.count
            filters: library.app.libraryFilters
            orders: [{ value: "title", text: "A to Z" }, { value: "played", text: "Last Played" }]
            order: App.settings.librarySort
            scrolled: view.at
            onOrdered: by => App.settings.librarySort = by
            onTaken: { Nav.column = -1; view.scrollTo(0); }
        }
        Item { width: 1; height: Theme.group }
        GameRows { id: rows; visible: library.app.shown.count > 0; width: view.width; games: library.app.shown; place: "library"; page: view }
        Item {
            width: view.width
            height: none.height + Theme.section
            visible: library.app.shown.count === 0
            Status {
                id: none
                y: Theme.section
                anchors.horizontalCenter: parent.horizontalCenter
                kind: "empty"
                title: "No games match these filters"
                Action { text: "Clear Filters"; onClicked: { filters.first(); library.app.libraryFilters.clear(); } }
            }
        }
    }
}
