import QtQuick
import Kumori

PanePage {
    id: page
    title: "Appearance"
    readonly property var s: App.settings

    Group {
        Entry { title: "Dynamic Background"; detail: "Matches the game you\u2019re looking at"; toggles: true; on: page.s.dynamicBackground; onClicked: page.s.dynamicBackground = !page.s.dynamicBackground }
        Entry { title: "Reduce Motion"; toggles: true; on: page.s.reduceMotion; onClicked: page.s.reduceMotion = !page.s.reduceMotion }
    }
}
