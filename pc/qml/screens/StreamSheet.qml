import QtQuick
import Kumori

// Resolution, frame rate and codec for the next launch, over the page.
FocusScope {
    id: sheet
    signal closed()
    Component.onCompleted: { Nav.push(sheet); swell.open = true; App.enter(sheet); }
    Component.onDestruction: Nav.pop(sheet)
    function leave() { swell.open = false; }
    Keys.onEscapePressed: leave()
    Keys.onBackPressed: leave()

    Swell { id: swell; onGone: sheet.closed() }
    Shield { onOutside: sheet.leave() }
    TapHandler { acceptedButtons: Qt.BackButton; onTapped: sheet.leave() }
    Rectangle { anchors.fill: parent; color: "#080808"; opacity: 0.86 * swell.shown }

    Column {
        anchors.centerIn: parent
        spacing: 34
        opacity: swell.shown
        scale: swell.grow
        Words { text: "Stream Settings"; size: Theme.title; weight: Font.Bold }
        Choice {
            title: "Resolution"
            options: [2160, 1440, 1080, 720].map(n => ({ value: n, text: n === 2160 ? "4K" : n + "p", can: App.player.modeAllowed(n, 60) }))
            value: App.settings.lines
            onPicked: v => { App.settings.lines = v; if (!App.player.modeAllowed(v, App.settings.fps)) App.settings.fps = App.player.modeAllowed(v, 120) ? 120 : 60; }
        }
        Choice {
            title: "Frame Rate"
            options: [60, 120, 240].map(n => ({ value: n, text: n + " fps", can: App.player.modeAllowed(App.settings.lines, n) }))
            value: App.settings.fps
            onPicked: v => App.settings.fps = v
        }
        Choice {
            title: "Codec"
            options: [{ value: "auto", text: "Auto" }, { value: "av1", text: "AV1" }, { value: "hevc", text: "HEVC" }, { value: "h264", text: "H.264" }]
            value: App.settings.codec
            onPicked: v => App.settings.codec = v
        }
    }
    component Choice: Column {
        id: choice
        property string title
        property var options
        property var value
        signal picked(var v)
        spacing: 14
        Words { text: choice.title; size: Theme.detail; weight: Font.DemiBold; color: Theme.tertiary }
        Row {
            spacing: 14
            Repeater {
                model: choice.options.length
                Action {
                    required property int index
                    readonly property var option: choice.options[index]
                    text: option.text
                    enabled: option.can !== false
                    selected: option.value === choice.value
                    landing: selected
                    width: (928 - 14 * (choice.options.length - 1)) / choice.options.length
                    height: 76
                    onClicked: choice.picked(option.value)
                }
            }
        }
    }
}
