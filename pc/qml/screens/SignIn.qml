import QtQuick
import Kumori

// The code to enter on the left, the same as a QR code on the right. Everything has its final
// size from the first frame, so nothing moves when the code arrives.
FocusScope {
    id: signIn
    readonly property var app: App.model
    readonly property bool has: app.signInCode !== ""
    Component.onCompleted: { Nav.push(signIn); first(); if (!has) app.beginSignIn(); }
    Component.onDestruction: Nav.pop(signIn)
    // The opening's mark goes to where this page has it, which then takes over.
    property bool marked: true
    function mark() { const s = word.width / 893, at = word.mapToItem(signIn, 448 * s, 144 * s); return Qt.vector3d(at.x, at.y, s); }
    function first() { (has ? browser : renew).forceActiveFocus(); }
    onHasChanged: if (Nav.scope === signIn && (!has || renew.activeFocus)) first()

    Row {
        anchors.centerIn: parent
        spacing: 120
        Column {
            width: 860
            spacing: Theme.group
            Image { id: word; opacity: signIn.marked ? 1 : 0; source: "qrc:/assets/kumori-wordmark.svg"; width: 260; height: width * implicitHeight / Math.max(1, implicitWidth); sourceSize.width: 780; fillMode: Image.PreserveAspectFit; Accessible.name: "Kumori" }
            Words { text: "Sign in to GeForce NOW"; size: Theme.title; weight: Font.Bold; Accessible.role: Accessible.Heading }
            Words { width: parent.width; text: "Sign in with your browser here, or scan the code with your phone."; color: Theme.secondary; wrapMode: Text.WordWrap }
            Item { width: 1; height: Theme.medium - Theme.group + 8 }
            Rectangle {
                width: 860
                height: 260
                radius: Theme.panelRadius
                color: Theme.grouped
                Column {
                    visible: signIn.has
                    x: 40
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.medium
                    Column {
                        spacing: 4
                        Words { text: "Go to"; size: Theme.detail; color: Theme.tertiary }
                        Words { text: signIn.app.signInAddress; size: Theme.shelf }
                    }
                    Column {
                        spacing: 4
                        Words { text: "Enter code"; size: Theme.detail; color: Theme.tertiary }
                        Words { text: signIn.app.signInCode.length === 8 ? signIn.app.signInCode.slice(0, 4) + " " + signIn.app.signInCode.slice(4) : signIn.app.signInCode; size: Theme.hero; weight: Font.Bold; font.letterSpacing: 3; font.features: { "tnum": 1, "zero": 1 } }
                    }
                }
                Press {
                    id: copy
                    visible: signIn.has
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 28
                    width: 72; height: 72
                    label: "Copy code"
                    followsPointer: false
                    property bool done: false
                    onClicked: { App.copy(signIn.app.signInCode); done = true; again.restart(); }
                    Timer { id: again; interval: 1600; onTriggered: copy.done = false }
                    Rectangle { anchors.fill: parent; radius: Theme.buttonRadius; color: copy.lit ? Theme.primary : copy.hovered ? "#26ffffff" : "transparent" }
                    Icon { anchors.centerIn: parent; name: copy.done ? "check" : "copy"; size: 32; color: copy.lit ? Theme.ink : Theme.secondary }
                }
                Row {
                    visible: !signIn.has
                    x: 40
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.group
                    Spinner { size: 44 }
                    Words { anchors.verticalCenter: parent.verticalCenter; text: "Getting a sign-in code\u2026"; color: Theme.secondary }
                }
            }
            Words { width: parent.width; text: signIn.app.signInNote || " "; size: Theme.callout - 2; color: Theme.secondary; maximumLineCount: 2; wrapMode: Text.WordWrap }
            Row {
                spacing: 20
                Action { id: browser; landing: true; text: "Open Browser"; icon: "arrow-square-out"; enabled: signIn.has; opacity: 1; onClicked: App.model.openSignInPage() }
                Action { id: renew; text: "Get a New Code"; icon: "arrow-clockwise"; onClicked: App.model.beginSignIn() }
            }
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 400
            height: 400
            radius: Theme.panelRadius
            color: signIn.has ? "white" : Theme.placeholder
            Behavior on color { ColorAnimation { duration: 180 } }
            Image {
                anchors.fill: parent
                anchors.margins: 32
                visible: signIn.has
                source: signIn.app.signInLink != "" ? "image://qr/" + encodeURIComponent(signIn.app.signInLink) : ""
                smooth: false
                Accessible.name: "QR code for signing in"
            }
        }
    }
}
