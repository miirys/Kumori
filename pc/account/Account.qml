import QtQuick
import QtWebEngine

// NVIDIA's own sign-in page and nothing around it. Kumori shows it in a panel of its own, and draws
// everything else there. The title says how far it is: what it does, where it is, the pointer it wants.
// With a sign-in from before there is nothing to show, and the sessions are read without it.
Window {
    id: window
    readonly property bool ask: Qt.application.arguments.includes("--ask")
    readonly property string home: "https://www.nvidia.com/en-us/account/gfn/playtime/details"
    property string state: "loading" // sign-in, reading
    property string pointer: "default"
    property bool over: false
    readonly property WebEngineView front: popup.item ?? page
    readonly property string host: String(front.url).split("/")[2] ?? ""
    title: [state, host || "-", pointer, popup.active || page.canGoBack && host !== first ? "back" : "-"].join(" ")
    property string first
    visibility: ask ? Window.Maximized : Window.Hidden
    flags: Qt.Window | Qt.FramelessWindowHint
    width: 460
    height: 680
    color: "transparent"

    function finish(answer) {
        if (over) return;
        over = true;
        console.log("ANSWER " + JSON.stringify(answer));
        Qt.quit();
    }
    function back() { if (popup.active) popup.active = false; else page.goBack(); }
    onClosing: finish({ state: "closed" })
    // The page is slow at times. Reading in the background gives up sooner than someone waiting.
    Timer { interval: window.ask ? 45000 : 30000; running: window.state !== "sign-in"; onTriggered: window.finish({ state: "error", why: "no answer" }) }
    Shortcut { sequences: ["Back", "Alt+Left"]; onActivated: window.back() }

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
            { name: "look", injectionPoint: WebEngineScript.DocumentCreation, worldId: WebEngineScript.ApplicationWorld, sourceCode: source("look.js").replace("CSS_TEXT", () => JSON.stringify(source("look.css"))) },
            { name: "pointer", injectionPoint: WebEngineScript.DocumentCreation, worldId: WebEngineScript.ApplicationWorld, runsOnSubFrames: true, sourceCode: source("pointer.js") },
            { name: "history", injectionPoint: WebEngineScript.DocumentCreation, worldId: WebEngineScript.MainWorld, sourceCode: source("history.js") }
        ];
        page.url = home;
    }

    component View: WebEngineView {
        profile: keep
        // Pages are laid out for this many points across, however large Kumori is.
        zoomFactor: Math.max(0.5, width / 460)
        onLoadingChanged: zoomFactor = Qt.binding(() => Math.max(0.5, width / 460))
        settings.focusOnNavigationEnabled: true
        settings.showScrollBars: true
        // NVIDIA's lies on the panel's glass. The others bring their own ground.
        backgroundColor: /^https:\/\/login\.(nvgs\.)?nvidia\.com\//.test(url) ? "transparent" : "#121214"
        function said(message) { if (message.startsWith("POINTER ")) window.pointer = message.slice(8); }
    }
    View {
        id: page
        anchors.fill: parent
        visible: !popup.active
        onLoadingChanged: i => {
            if (i.status === WebEngineView.LoadFailedStatus && i.errorDomain !== WebEngineView.HttpErrorDomain && i.errorCode !== -3) { window.finish({ state: "error", why: "no connection" }); return; }
            if (i.status !== WebEngineView.LoadSucceededStatus) return;
            if (String(i.url).split("/")[2] === "www.nvidia.com") { window.state = "reading"; return; }
            // A sign-in from before passes through here without stopping.
            settled.restart();
        }
        onJavaScriptConsoleMessage: (level, message) => {
            said(message);
            if (message.startsWith("KUMORI ") && String(url).split("/")[2] === "www.nvidia.com") window.finish(JSON.parse(message.slice(7)));
        }
        onNewWindowRequested: r => { popup.active = true; popup.item.acceptAsNewWindow(r); }
    }
    // Google and the others may ask in a window of their own, which opens over the page instead.
    Loader {
        id: popup
        active: false
        anchors.fill: parent
        sourceComponent: View {
            onJavaScriptConsoleMessage: (level, message) => said(message)
            onWindowCloseRequested: popup.active = false
        }
    }
    Timer {
        id: settled
        interval: 700
        onTriggered: {
            if (String(page.url).split("/")[2] === "www.nvidia.com") return;
            if (!window.ask) { window.finish({ state: "sign-in" }); return; }
            if (!window.first) window.first = String(page.url).split("/")[2];
            window.state = "sign-in";
        }
    }
}
