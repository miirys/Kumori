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
        topSpace: 164
        spacing: Theme.group

        Press {
            id: box
            x: Theme.safeX
            width: Math.min(1100, view.width - 2 * Theme.safeX)
            height: 92
            label: "Search games"
            activeFocusOnTab: false
            followsPointer: false
            onClicked: field.forceActiveFocus()
            Rectangle { anchors.fill: parent; radius: Theme.panelRadius; color: field.activeFocus ? "#33ffffff" : box.hovered ? "#26ffffff" : "#1affffff"; Behavior on color { ColorAnimation { duration: 140 } } }
            Icon { id: glass; x: 30; anchors.verticalCenter: parent.verticalCenter; name: "magnifying-glass"; size: 38; color: Theme.secondary }
            TextInput {
                id: field
                anchors { left: glass.right; leftMargin: 22; right: clear.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                activeFocusOnTab: true
                font.family: "Kumori Display"
                font.weight: Font.DemiBold
                font.pixelSize: 38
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
                Keys.onReturnPressed: App.move(Nav.scope, Qt.Key_Down)
                Keys.onEnterPressed: App.move(Nav.scope, Qt.Key_Down)
                Words { visible: !field.text && !field.preeditText; text: "Games"; size: 38; color: Theme.tertiary; anchors.verticalCenter: parent.verticalCenter }
            }
            Press {
                id: clear
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: 64
                height: 64
                label: "Clear"
                activeFocusOnTab: false
                followsPointer: false
                visible: field.text !== ""
                onClicked: { field.clear(); field.forceActiveFocus(); }
                Rectangle { anchors.fill: parent; radius: 16; color: clear.hovered ? "#33ffffff" : "transparent" }
                Icon { anchors.centerIn: parent; name: "x"; size: 30; color: Theme.secondary }
            }
        }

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
        Words {
            visible: search.state_ === "idle"
            width: view.width
            topPadding: Theme.section
            horizontalAlignment: Text.AlignHCenter
            text: "Search by title"
            color: Theme.tertiary
        }
        Words { visible: rows.visible; x: Theme.safeX; topPadding: Theme.group; text: "Games"; size: Theme.shelf; Accessible.role: Accessible.Heading }
        GameRows { id: rows; visible: App.model.results.count > 0 && (search.state_ === "found" || search.state_ === "searching"); width: view.width; games: App.model.results; place: "search"; page: view }
    }
}
