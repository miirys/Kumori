import QtQuick
import Kumori

// The ad in a free plan's queue, with how long it still takes and its sound. It is as wide as what
// it stands over, and gone when there is none.
FocusScope {
    id: ad
    property var under: null
    property real strength: 1
    readonly property var ads: App.player.ads
    // As it last was, on its way out.
    property int remains: 0
    property bool held: false
    function read() { if (ads.showing) { remains = ads.left; held = ads.held; } }
    Component.onCompleted: read()
    Connections {
        target: ad.ads
        function onChanged() { ad.read(); }
        function onLeftChanged() { ad.read(); }
    }
    Spring { id: here; to: ad.ads.showing ? 1 : 0; response: App.reduced ? 0.09 : 0.5; damping: 1; near: 0.002 }

    height: picture.height + 18 + sound.height
    enabled: ads.showing
    visible: here.value > 0.004
    opacity: strength * Math.min(1, here.value)
    transform: Translate { y: App.reduced ? 0 : 28 * (1 - here.value) }

    Item {
        id: picture
        width: parent.width
        height: Math.round(width * 9 / 16)
        Item {
            id: film
            anchors.fill: parent
            visible: false
            layer.enabled: true
            layer.textureSize: Theme.pixels(width, height)
            Rectangle { anchors.fill: parent; color: "black" }
            AdPicture { anchors.fill: parent; ads: ad.ads }
        }
        // With the round corners pictures have everywhere.
        ShaderEffect {
            anchors.fill: parent
            fragmentShader: "qrc:/shaders/art.frag.qsb"
            readonly property color empty: "black"
            readonly property size size: Qt.size(width, height)
            readonly property real radius: Theme.panelRadius
            readonly property real underAspect: 0
            readonly property real overAspect: width / height
            readonly property real underAmount: 0
            readonly property real overAmount: 1
            readonly property real shade: 0
            readonly property real scrim: 0
            readonly property real dissolve: 0
            readonly property real dim: 0
            readonly property real glow: 0
            readonly property point focal: Qt.point(0.5, 0.5)
            readonly property real calm: 0
            readonly property real part: 1
            readonly property variant under: film
            readonly property variant over: film
        }
        Accessible.role: Accessible.Graphic
        Accessible.name: "Ad"
    }
    Words {
        anchors.verticalCenter: sound.verticalCenter
        text: (ad.remains > 1 ? "Ad, " + ad.remains + " seconds left" : ad.remains === 1 ? "Ad, 1 second left" : "Ad") + (ad.held ? ". The queue is paused until it ends" : "")
        size: Theme.caption
        color: Theme.secondary
    }
    Action {
        id: sound
        anchors { right: parent.right; bottom: parent.bottom }
        focus: true
        under: ad.under
        textSize: Theme.caption
        icon: ad.ads.muted ? "speaker-slash" : "speaker-high"
        text: ad.ads.muted ? "Unmute" : "Mute"
        onClicked: ad.ads.muted = !ad.ads.muted
    }
}
