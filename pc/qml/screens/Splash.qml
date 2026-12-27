import QtQuick
import QtQuick.Window
import Kumori

// The opening. Kumori means cloudy: the mark gathers out of a bank of cloud, stays while the cloud
// goes by, and the cloud parts over the page. The page is made while this is on screen, which can
// hold up everything the interface thread does, so all that moves here runs on the render thread.
Item {
    id: splash
    property bool made: false  // there is a page under it
    property bool done: false  // and nothing more to wait for
    property bool over: false  // it closes over a page that is up, and does not start from black
    property vector3d goal     // where the mark goes: the middle, and points for one of its units
    // The page is drawn a few times out of sight before it is needed. The first time takes the
    // graphics card a moment, which only shows while something moves fast.
    readonly property bool drawn: leaving || calm && made && (done || frames < 3)
    property int frames: 0
    property bool calm: false
    // Reduce Motion fades it all in and out. A weak graphics card draws the cloud small, and either
    // of the two has the mark as a picture that fades.
    readonly property bool plain: App.reduced || !App.rich
    opacity: App.reduced ? 0 : 1
    property bool leaving: false
    signal closed() // nothing under it is to be seen
    signal parting()
    signal gone()

    Accessible.role: Accessible.StaticText
    Accessible.name: late.on ? late.text : "Kumori"
    onDoneChanged: frames = 0
    readonly property bool ready: calm && made && done && (App.reduced || frames >= 3)
    onReadyChanged: {
        if (!ready || leaving) return;
        parting(); // the page says where the mark goes
        leaving = true;
    }
    Connections {
        target: splash.Window.window
        enabled: !splash.leaving && (!settle.begun || splash.drawn)
        function onFrameSwapped() { if (!settle.begun) { settle.begun = true; settle.start(); } else if (splash.drawn) splash.frames++; }
    }
    Timer { id: settle; property bool begun: false; interval: App.reduced ? 500 : 740; onTriggered: { splash.calm = true; splash.closed(); } }

    ShaderEffect {
        id: sky
        anchors.fill: parent
        fragmentShader: "qrc:/shaders/splash.frag.qsb"
        layer.enabled: splash.plain
        layer.smooth: true
        layer.textureSize: Theme.pixels(width / 3, height / 3)
        property real clock: App.reduced ? 3 : 0
        property real leave: 0
        readonly property size size: Qt.size(width, height)
        readonly property vector3d mark: Qt.vector3d(width / 2, height / 2, splash.plain ? 0 : splash.unit)
        readonly property vector3d goal: splash.goal
        readonly property color canvas: Theme.canvas
        readonly property real over: splash.over ? 1 : 0
        readonly property variant cloud: noise
        readonly property variant field: word
        UniformAnimator { target: sky; uniform: "clock"; from: 0; to: 3600; duration: 3600000; running: !App.reduced }
        OpacityAnimator { target: splash; from: 0; to: 1; duration: 240; running: App.reduced && !splash.leaving }
        UniformAnimator { target: sky; uniform: "leave"; from: 0; to: 1; duration: 800; running: splash.leaving && !App.reduced; onFinished: splash.gone() }
        OpacityAnimator { target: splash; from: 1; to: 0; duration: 200; running: splash.leaving && App.reduced; onFinished: splash.gone() }
    }
    Image { id: noise; visible: false; source: "qrc:/assets/cloud.png" }
    Image { id: word; visible: false; source: "qrc:/assets/kumori-wordmark-field.png" }

    readonly property real unit: 0.58
    Image {
        id: still
        visible: splash.plain
        source: visible ? "qrc:/assets/kumori-wordmark.svg" : ""
        x: splash.width / 2 - 448 * splash.unit
        y: splash.height / 2 - 144 * splash.unit
        width: 893 * splash.unit
        sourceSize.width: Math.ceil(width * Theme.density)
        fillMode: Image.PreserveAspectFit
        opacity: App.reduced ? 1 : 0
        OpacityAnimator { target: still; from: 0; to: 1; duration: 600; easing.type: Easing.InOutQuad; running: splash.plain && !App.reduced && !splash.leaving }
        OpacityAnimator { target: still; from: 1; to: 0; duration: 300; easing.type: Easing.InOutQuad; running: splash.plain && !App.reduced && splash.leaving }
    }

    Words {
        id: late
        property bool on: false
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height / 2 + 96
        text: "Still connecting"
        size: Theme.callout
        color: Theme.secondary
        opacity: 0
        Accessible.ignored: true
        Timer { interval: 8000; running: !splash.done; onTriggered: late.on = true }
        OpacityAnimator { target: late; from: 0; to: 1; duration: 600; easing.type: Easing.OutCubic; running: late.on && !splash.leaving }
        OpacityAnimator { target: late; to: 0; duration: 160; running: late.on && splash.leaving }
    }
}
