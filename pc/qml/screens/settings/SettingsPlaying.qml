import QtQuick
import Kumori

PanePage {
    id: page
    title: "While Playing"
    readonly property var s: App.settings
    readonly property bool keeps: { App.model.plan; App.model.tier; return App.player.keepingAllowed(); }

    Group {
        title: "Screen"
        Entry { title: "Full Screen"; toggles: true; on: page.s.fullscreen; onClicked: page.s.fullscreen = !page.s.fullscreen }
        Entry {
            title: "Stats"; value: Name.stats[page.s.stats] ?? "Off"; picks: true
            onClicked: page.host.choose(title, Name.options(Name.stats), () => page.s.stats, v => page.s.stats = v)
        }
        Entry {
            title: "Stats Position"; value: Name.corners[page.s.statsCorner] ?? "Top right"; picks: true
            onClicked: page.host.choose(title, Name.options(Name.corners), () => page.s.statsCorner, v => page.s.statsCorner = v)
        }
    }
    Group {
        title: "Session"
        Entry { title: "Save Game Settings"; enabled: page.keeps; detail: page.keeps ? "Graphics changes you make in a game are there next time" : (App.model.plan, App.player.lockedNote()); toggles: true; on: page.keeps && page.s.saveGameSettings; onClicked: page.s.saveGameSettings = !page.s.saveGameSettings }
        Entry {
            title: "End Idle Sessions"; detail: "Ends a game you have left alone, to save playtime"; value: page.s.idleMinutes > 0 ? "After " + Name.minutes(page.s.idleMinutes) : "Off"; picks: true
            onClicked: page.host.choose(title, [0, 5, 15, 30, 60].map(n => ({ value: n, text: Name.minutes(n), note: n === 30 ? "Default" : "" })), () => page.s.idleMinutes, v => page.s.idleMinutes = v)
        }
    }
}
