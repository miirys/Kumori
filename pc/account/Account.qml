import QtQuick
import QtWebEngine

// NVIDIA's own sign-in, in a window that looks like Kumori's. It is only shown when there is
// something to do in it: with a sign-in from before, the sessions are read without it.
Window {
    id: window
    readonly property var given: Qt.application.arguments
    readonly property bool ask: given.includes("--ask")
    readonly property string home: "https://www.nvidia.com/en-us/account/gfn/playtime/details"
    property string state: "loading" // sign-in, reading, done, error
    property string host: ""
    property int count: 0
    property bool over: false
    width: 1080
    height: 800
    minimumWidth: 860
    minimumHeight: 640
    color: "#080808"
    title: "Sign in to NVIDIA"
    flags: Qt.Window | Qt.FramelessWindowHint
    visible: ask

    function finish(answer) {
        if (over) return;
        over = true;
        console.log("ANSWER " + JSON.stringify(answer));
        if (ask && answer.state === "ok") { count = answer.sessionHistory.length; state = "done"; leave.start(); } else Qt.quit();
    }
    function fail(why) {
        if (!ask) { finish({ state: "error", why: why }); return; }
        state = "error";
    }
    function again() { state = "loading"; page.url = home; page.reload(); }
    onClosing: { if (!over) finish({ state: "closed" }); Qt.quit(); }
    Timer { id: leave; interval: 1600; onTriggered: Qt.quit() }
    // The page is slow at times. Reading in the background gives up sooner than someone waiting.
    Timer { interval: window.ask ? 45000 : 30000; running: window.state === "loading" || window.state === "reading"; onTriggered: window.fail("no answer") }

    FontLoader { id: display; source: "../assets/fonts/KumoriDisplay-Bold.ttf" }
    FontLoader { id: words; source: "../assets/fonts/KumoriText-Regular.ttf" }
    FontLoader { source: "../assets/fonts/KumoriText-SemiBold.ttf" }
    FontLoader { id: signs; source: "../assets/fonts/KumoriIcons-Bold.ttf" }

    function source(name) { const r = new XMLHttpRequest(); r.open("GET", Qt.resolvedUrl(name), false); r.send(); return r.responseText; }
    WebEngineProfile {
        id: keep
        storageName: "nvidia"
        persistentCookiesPolicy: WebEngineProfile.ForcePersistentCookies
        httpCacheMaximumSize: 48 * 1024 * 1024
    }
    Component.onCompleted: {
        keep.offTheRecord = false;
        keep.userScripts.collection = [
            { name: "look", injectionPoint: WebEngineScript.DocumentCreation, worldId: WebEngineScript.ApplicationWorld, sourceCode: source("look.js").replace("CSS_TEXT", JSON.stringify(source("look.css"))) },
            { name: "history", injectionPoint: WebEngineScript.DocumentCreation, worldId: WebEngineScript.MainWorld, sourceCode: source("history.js") }
        ];
        page.url = home;
    }

    Item {
        id: side
        width: Math.min(400, window.width * 0.37)
        height: parent.height
        DragHandler { target: null; onActiveChanged: if (active) window.startSystemMove() }
        Column {
            x: 48
            y: 48
            width: parent.width - 72
            spacing: 14
            Image { source: "../assets/kumori-wordmark.svg"; width: 124; height: width * implicitHeight / Math.max(1, implicitWidth); sourceSize.width: 372; fillMode: Image.PreserveAspectFit }
            Item { width: 1; height: 26 }
            Text { width: parent.width; text: "Sign in to NVIDIA"; color: "white"; font.family: display.name; font.pixelSize: 32; font.weight: Font.Bold; wrapMode: Text.WordWrap; lineHeight: 1.08 }
            Text { width: parent.width; text: "To load your GeForce NOW playtime"; color: "#c5c5c5"; font.family: words.name; font.pixelSize: 16; wrapMode: Text.WordWrap; lineHeight: 1.25 }
        }
        Column {
            x: 48
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 48
            width: parent.width - 72
            spacing: 4
            Text { text: window.host; color: "#9a9a9a"; font.family: words.name; font.pixelSize: 14; elide: Text.ElideRight; width: parent.width }
        }
    }

    Item {
        id: place
        x: side.width
        width: parent.width - x
        height: parent.height
        WebEngineView {
            id: page
            anchors { fill: parent; topMargin: 56; rightMargin: 24; bottomMargin: 24 }
            profile: keep
            backgroundColor: "#080808"
            zoomFactor: 1
            visible: opacity > 0
            opacity: window.state === "sign-in" ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
            settings.focusOnNavigationEnabled: true
            onUrlChanged: window.host = String(url).split("/")[2] ?? ""
            onLoadingChanged: i => {
                if (i.status === WebEngineView.LoadFailedStatus && i.errorDomain !== WebEngineView.HttpErrorDomain && i.errorCode !== -3) { window.fail("no connection"); return; }
                if (i.status !== WebEngineView.LoadSucceededStatus || window.over) return;
                const at = String(i.url).split("/")[2] ?? "";
                if (at === "www.nvidia.com") { window.state = "reading"; return; }
                // A sign-in from before passes through here without stopping.
                settled.restart();
            }
            onJavaScriptConsoleMessage: (level, message, line, from) => {
                if (!message.startsWith("KUMORI ") || String(page.url).split("/")[2] !== "www.nvidia.com") return;
                const answer = JSON.parse(message.slice(7));
                if (answer.state === "ok") window.finish(answer); else window.fail(answer.why);
            }
            onNewWindowRequested: r => { popup.active = true; popup.item.acceptAsNewWindow(r); }
        }
        Timer {
            id: settled
            interval: 900
            onTriggered: {
                if (String(page.url).split("/")[2] === "www.nvidia.com" || window.over) return;
                if (window.ask) window.state = "sign-in"; else window.finish({ state: "sign-in" });
            }
        }
        // Google and the others may ask in a window of their own, which opens over the page instead.
        Loader {
            id: popup
            active: false
            anchors.fill: page
            sourceComponent: WebEngineView {
                profile: keep
                backgroundColor: "#080808"
                onUrlChanged: window.host = String(url).split("/")[2] ?? ""
                onWindowCloseRequested: { window.host = String(page.url).split("/")[2] ?? ""; popup.active = false; }
            }
        }

        Column {
            anchors.centerIn: parent
            width: 340
            spacing: 18
            opacity: window.state === "sign-in" ? 0 : 1
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
            Item {
                visible: window.state === "loading" || window.state === "reading"
                width: 36
                height: 36
                anchors.horizontalCenter: parent.horizontalCenter
                RotationAnimator on rotation { from: 0; to: 360; duration: 900; loops: Animation.Infinite; running: window.visible && window.state !== "sign-in" }
                Repeater {
                    model: 8
                    Rectangle { required property int index; x: 16; width: 4; height: 11; radius: 2; color: "white"; opacity: 0.15 + 0.85 * index / 7; transform: Rotation { origin.x: 2; origin.y: 18; angle: 45 * index } }
                }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: "white"
                font.family: words.name
                font.pixelSize: 18
                font.weight: Font.DemiBold
                text: ({ loading: "Loading", reading: "Loading playtime", done: window.count === 1 ? "1 session added" : window.count + " sessions added", error: "Can\u2019t reach NVIDIA" })[window.state] ?? ""
            }
            Button { visible: window.state === "error"; anchors.horizontalCenter: parent.horizontalCenter; text: "Try Again"; onClicked: window.again() }
        }
        Button { visible: popup.active; x: 0; y: 6; plain: true; text: "Back"; onClicked: { popup.active = false; window.host = String(page.url).split("/")[2] ?? ""; } }
        Button { anchors { right: parent.right; rightMargin: 18; top: parent.top; topMargin: 10 } plain: true; sign: String.fromCodePoint(0xe4f6); text: "Close"; onClicked: window.close() }
    }
    Shortcut { sequence: "Escape"; onActivated: window.close() }

    component Button: Item {
        id: button
        property string text
        property string sign
        property bool plain: false
        readonly property bool lit: hover.hovered || activeFocus
        signal clicked
        width: sign ? 40 : label.implicitWidth + 48
        height: plain ? 40 : 48
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        Keys.onReturnPressed: clicked()
        Keys.onSpacePressed: clicked()
        Rectangle { anchors.fill: parent; radius: height / 2; color: button.plain ? button.lit ? "#2a2a2e" : "transparent" : "white"; scale: tap.pressed ? 0.96 : 1; Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } } }
        Text { id: label; anchors.centerIn: parent; text: button.sign || button.text; color: button.plain ? "#c5c5c5" : "#121212"; font.family: button.sign ? signs.name : words.name; font.pixelSize: button.sign ? 20 : 16; font.weight: button.sign ? Font.Normal : Font.DemiBold }
        HoverHandler { id: hover }
        TapHandler { id: tap; onTapped: button.clicked() }
    }
}
