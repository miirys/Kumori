import QtQuick
import Kumori

// The player's picture, round, or the first letters of their name while they have none. Every one of
// them follows Profile, so they all change together.
Item {
    id: portrait
    property real size: 56
    property real shine: 0 // more light on it, under focus or the pointer
    property color disc: "#2b2b2e"
    readonly property string letters: {
        const words = App.model.userName.trim().split(/\s+/).filter(w => w !== "");
        const first = w => Array.from(w)[0].toUpperCase();
        return words.length === 0 ? "" : words.length === 1 ? first(words[0]) : first(words[0]) + first(words[words.length - 1]);
    }
    // How much of the letters is there: none under a picture that is only still being read.
    readonly property real bare: (plain(one) ? 1 - Profile.across : 0) + (plain(two) ? Profile.across : 0)
    function plain(image) { return image.source.toString() === "" || image.status === Image.Error; }
    width: size
    height: size

    component Place: Image {
        visible: false
        asynchronous: true
        mipmap: true
        onStatusChanged: if (status === Image.Ready || status === Image.Error) Profile.decoded(source)
    }
    Place { id: one; source: Profile.first }
    Place { id: two; source: Profile.second }
    ShaderEffect {
        anchors.fill: parent
        readonly property var first: one
        readonly property var second: two
        readonly property point there: Qt.point(one.status === Image.Ready ? 1 : 0, two.status === Image.Ready ? 1 : 0)
        readonly property real across: Profile.across
        readonly property real shine: portrait.shine
        readonly property color disc: portrait.disc
        fragmentShader: "qrc:/shaders/portrait.frag.qsb"
    }
    Words {
        anchors.centerIn: parent
        visible: opacity > 0.004
        opacity: portrait.bare
        text: portrait.letters
        size: Math.round(portrait.size * (text.length > 1 ? 0.38 : 0.44))
        weight: Font.DemiBold
        color: Theme.secondary
        Accessible.ignored: true
    }
    Icon { anchors.centerIn: parent; visible: portrait.letters === "" && opacity > 0.004; opacity: portrait.bare; name: "user-circle"; size: portrait.size * 0.7; color: Theme.secondary }
}
