import QtQuick
import Kumori

Item {
    id: search
    property bool current: true
    property alias at: view.at
    property alias text: field.text
    readonly property string wanted: field.text.trim()
    readonly property string state_: App.model.searchState
    function toTop() { view.scrollTo(0); }
    function first() { field.forceActiveFocus(); }

    Page {
        id: view
        anchors.fill: parent
        current: search.current
        topSpace: 150
        spacing: Theme.group

        // The title is typed straight onto the page, over a line as wide as what it finds.
        Press {
            id: box
            x: Theme.safeX
            width: view.width - 2 * Theme.safeX
            height: 104
            label: "Search games"
            activeFocusOnTab: false
            followsPointer: false
            onClicked: field.forceActiveFocus()
            HoverHandler { cursorShape: Qt.IBeamCursor }
            Icon { id: glass; anchors.verticalCenter: field.verticalCenter; name: "magnifying-glass"; size: 50; color: field.text ? Theme.primary : Theme.secondary }
            TextInput {
                id: field
                y: 8
                anchors { left: glass.right; leftMargin: 26; right: clear.left; rightMargin: 16 }
                activeFocusOnTab: true
                font.family: "Kumori Display"
                font.weight: Font.Bold
                font.pixelSize: Theme.title
                font.letterSpacing: -0.8
                color: Theme.primary
                selectionColor: "#66ffffff"
                selectedTextColor: Theme.primary
                selectByMouse: true
                clip: true
                maximumLength: 80
                inputMethodHints: Qt.ImhNoPredictiveText
                Accessible.name: "Search games"
                onTextChanged: { App.model.search(text); view.jump(0); }
                onActiveFocusChanged: if (activeFocus) { Nav.column = -1; view.scrollTo(0); }
                Keys.onEscapePressed: e => { if (text) text = ""; else e.accepted = false; }
                Keys.onReturnPressed: { if (!App.pad || !letters.first()) App.move(Nav.scope, Qt.Key_Down); }
                Keys.onEnterPressed: App.move(Nav.scope, Qt.Key_Down)
                Words { visible: !field.text && !field.preeditText; text: "Search by title"; size: Theme.title; weight: Font.Bold; font.letterSpacing: -0.8; color: "#80ffffff"; anchors.verticalCenter: parent.verticalCenter }
            }
            Press {
                id: clear
                anchors.right: parent.right
                anchors.verticalCenter: field.verticalCenter
                width: 64
                height: 64
                label: "Clear"
                activeFocusOnTab: false
                followsPointer: false
                visible: field.text !== ""
                onClicked: { field.clear(); field.forceActiveFocus(); }
                HoverHandler { cursorShape: Qt.ArrowCursor }
                Rectangle { anchors.fill: parent; radius: height / 2; color: clear.hovered ? "#33ffffff" : "#1affffff"; Behavior on color { ColorAnimation { duration: 110 } } }
                Icon { anchors.centerIn: parent; name: "x"; size: 28; color: Theme.primary }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 2
                color: field.activeFocus ? "#73ffffff" : box.hovered ? "#59ffffff" : "#33ffffff"
                Behavior on color { ColorAnimation { duration: 140 } }
            }
        }

        Letters { id: letters; x: Theme.safeX; width: 900; into: field; plain: true; onActiveFocusChanged: if (activeFocus) view.scrollTo(0) }

        Item {
            width: view.width
            height: status.height + Theme.section
            visible: search.state_ === "failed" || search.state_ === "none"
            Status {
                id: status
                y: Theme.section
                anchors.horizontalCenter: parent.horizontalCenter
                kind: search.state_ === "failed" ? "error" : "empty"
                title: search.state_ === "failed" ? "Couldn\u2019t reach GeForce NOW" : "No results for \u201c" + search.wanted + "\u201d"
                Action { visible: search.state_ === "failed"; text: "Try Again"; icon: "arrow-clockwise"; onClicked: App.model.search(field.text) }
            }
        }
        Item {
            width: view.width
            height: 200
            visible: search.state_ === "searching" && App.model.results.count === 0
            Spinner { anchors.centerIn: parent }
        }
        // Until something is typed: the games most likely to be looked for.
        Item {
            width: view.width
            height: lately.height + Theme.group
            visible: search.state_ === "idle" && App.model.recent.count > 0
            Shelf { id: lately; y: Theme.group; width: parent.width; title: "Recently played"; games: App.model.recent; place: "lately"; page: view }
        }
        Words { visible: rows.visible; x: Theme.safeX; height: implicitHeight - Theme.medium; topPadding: Theme.group; text: "Games"; size: Theme.shelf; Accessible.role: Accessible.Heading }
        GameRows { id: rows; visible: App.model.results.count > 0 && (search.state_ === "found" || search.state_ === "searching"); width: view.width; games: App.model.results; place: "search"; page: view }
    }
}
