import QtQuick
import Kumori

PanePage {
    id: page
    title: "Sound"
    readonly property var s: App.settings

    Group {
        Slide {
            width: parent.width
            title: "Game Volume"
            said: Name.percent(page.s.volume)
            label: title + ", " + said
            from: 0; to: 100; step: 5
            value: page.s.volume
            onMoved: v => page.s.volume = v
        }
        Entry { title: "Mute in the Background"; toggles: true; on: page.s.muteAway; onClicked: page.s.muteAway = !page.s.muteAway }
        Entry {
            title: "Surround Sound"; value: Name.audio[page.s.audioLayout] ?? "Automatic"; picks: true
            readonly property bool wide: page.s.lines > 1080 || page.s.fps > 60
            onClicked: page.host.choose(title, Name.options(Name.audio).map(o => Object.assign(o, { note: !wide && o.value.indexOf(".") > 0 ? "1440p or 120 fps" : "" })), () => page.s.audioLayout, v => page.s.audioLayout = v)
        }
    }
}
