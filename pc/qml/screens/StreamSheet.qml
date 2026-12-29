import QtQuick
import Kumori

// Resolution, frame rate and codec for the next launch, over the page.
FocusScope {
    id: sheet
    signal closed()
    readonly property alias behind: behind
    readonly property string plan: App.model.plan + App.model.tier
    Component.onCompleted: { Nav.push(sheet); swell.open = true; App.enter(sheet); }
    Component.onDestruction: Nav.pop(sheet)
    function leave() { swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; waits: true; onGone: sheet.closed() }
    Behind { id: behind; page: Nav.page }
    Shield { onOutside: sheet.leave() }
    TapHandler { acceptedButtons: Qt.BackButton; onTapped: sheet.leave() }
    Rectangle { anchors.fill: parent; color: "black"; opacity: (behind.clear ? 0.42 : 0.6) * swell.shown }

    Item {
        anchors.centerIn: parent
        width: 928 + 128
        height: choices.height + 116
        opacity: swell.shown
        scale: swell.grow
        Sheet { anchors.fill: parent; behind: sheet.behind }
        Column {
            id: choices
            anchors.centerIn: parent
            spacing: 34
            Words { text: "Stream Settings"; size: Theme.heading; weight: Font.Bold }
            Choice {
                title: "Resolution"
                options: [720, 1080, 1440, 2160].map(n => ({ value: n, text: n === 2160 ? "4K" : n + "p", can: (sheet.plan, App.player.modeAllowed(n, 60)) }))
                value: App.settings.lines
                onPicked: v => { App.settings.lines = v; App.settings.fps = App.player.rateFor(v, App.settings.fps); }
            }
            Choice {
                title: "Frame Rate"
                options: Name.rates.slice().reverse().map(n => ({ value: n, text: n + " fps", can: (sheet.plan, App.player.modeAllowed(App.settings.lines, n)) }))
                value: App.settings.fps
                onPicked: v => App.settings.fps = v
            }
            Choice {
                title: "Video Codec"
                options: [{ value: "auto", text: "Automatic" }, { value: "av1", text: "AV1" }, { value: "hevc", text: "HEVC" }, { value: "h264", text: "H.264" }]
                value: App.settings.codec
                onPicked: v => App.settings.codec = v
            }
        }
    }
    component Choice: Column {
        id: choice
        property string title
        property var options
        property var value
        signal picked(var v)
        spacing: 14
        Words { text: choice.title; size: Theme.detail; weight: Font.DemiBold; color: Theme.secondary }
        Segments {
            under: sheet.behind.clear
            over: sheet.behind.frost
            each: (928 - 8) / choice.options.length
            height: 76
            textSize: Theme.body
            label: choice.title
            options: choice.options
            value: choice.value
            onPicked: v => { if (swell.open) choice.picked(v); }
        }
    }
}
