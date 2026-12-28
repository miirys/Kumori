import QtQuick
import Kumori

// One picture filling its frame, and the next one covering it when it changes.
ShaderEffect {
    id: art
    property url source
    property real radius: 0
    property real scrim: 0
    property real dissolve: 0
    property real dim: 0
    property real calm: 0 // 1 behind everything, where a bright picture is held down
    readonly property real glow: 0
    readonly property real part: 1
    property real shade: 0
    property color empty: "transparent"
    property point focal: Qt.point(0.5, 0.5)
    // How wide the picture is drawn, for decoding it no larger than that.
    property real drawn: width
    property int lines: 0 // or how many lines to decode it at, for a picture that has to fill the height
    property bool sharp: true
    property int crossing: 180 // how long the next one takes to cover it
    readonly property bool ready: overAmount >= 1 || underAmount >= 1
    readonly property bool failed: (flip ? a : b).status === Image.Error

    readonly property size size: Qt.size(width, height)
    property variant under: flip ? b : a
    property variant over: flip ? a : b
    property bool flip: false
    property real underAmount: 0
    property real overAmount: 0
    readonly property real underAspect: aspect(flip ? b : a)
    readonly property real overAspect: aspect(flip ? a : b)

    function aspect(i) { return i.source != "" && i.implicitHeight > 0 ? i.implicitWidth / i.implicitHeight : 0; }

    fragmentShader: "qrc:/shaders/art.frag.qsb"

    // The coming picture loads out of sight and covers the old one only once it is ready.
    onSourceChanged: next()
    Component.onCompleted: if (source != "" && a.source == "" && b.source == "") next()
    function next() {
        cover.stop();
        if (overAmount > 0) {
            flip = !flip;
            underAmount = overAmount;
        }
        overAmount = 0;
        const i = flip ? a : b;
        i.source = "";
        i.source = source;
        if (i.status === Image.Ready) arrive(i, true);
    }
    function arrive(i, atOnce) {
        if (i !== (flip ? a : b) || i.source == "") return;
        if (atOnce && underAmount === 0) { cover.stop(); overAmount = 1; return; }
        cover.start();
    }
    NumberAnimation {
        id: cover
        target: art
        property: "overAmount"
        to: 1
        duration: App.reduced ? 90 : art.crossing
        easing.type: Easing.InOutQuad
        onFinished: art.underAmount = 0
    }
    Image {
        id: a
        visible: false
        asynchronous: true
        retainWhileLoading: true
        mipmap: !art.sharp || art.calm > 0
        sourceSize: art.lines > 0 ? Qt.size(0, art.lines) : Qt.size(Math.ceil(art.drawn * Theme.density / 160) * 160, 0)
        onStatusChanged: if (status === Image.Ready) art.arrive(a, false)
    }
    Image {
        id: b
        visible: false
        asynchronous: true
        retainWhileLoading: true
        mipmap: !art.sharp || art.calm > 0
        sourceSize: a.sourceSize
        onStatusChanged: if (status === Image.Ready) art.arrive(b, false)
    }
}
