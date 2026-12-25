import QtQuick
import Kumori

PanePage {
    id: page
    title: "Controllers"
    readonly property var speeds: [0.35, 0.5, 0.7, 1, 1.3, 1.6, 2]
    Component.onCompleted: App.pads.watch(true)
    Component.onDestruction: App.pads.watch(false)

    Group {
        title: "Connected"
        order: 1
        Entry { visible: App.pads.count === 0; title: "None"; order: 1 }
        Repeater {
            model: App.pads.list.length
            Entry {
                required property int index
                readonly property var modelData: App.pads.list[index] ?? ({ name: "", battery: -1, rumble: false, slot: -1 })
                title: modelData.name
                icon: "game-controller"
                value: modelData.battery >= 0 ? modelData.battery + "%" : ""
                detail: "Full controller" + (modelData.rumble ? ", Rumble" : "")
                order: index + 1
                onClicked: App.pads.shake(modelData.slot)
            }
        }
    }
    Group {
        title: "Input Test"
        order: 3
        visible: App.pads.count > 0
        InputPicture {}
    }
    Group {
        title: "In a Game"
        order: 4
        Entry { title: "Kumori Menu"; value: "Hold Menu"; order: 4 }
        Entry { title: "Mouse Mode"; value: "Click both sticks"; order: 5 }
    }
    Group {
        title: "Mouse Mode"
        order: 6
        Entry {
            title: "Mouse Sensitivity"
            value: Math.round(App.settings.mouseSpeed * 100) + "%"
            order: 7
            onClicked: {
                const i = page.speeds.findIndex(v => Math.abs(v - App.settings.mouseSpeed) < 0.01);
                App.settings.mouseSpeed = page.speeds[((i < 0 ? 3 : i) + 1) % page.speeds.length];
            }
        }
    }
    Group {
        title: "Pair"
        order: 8
        Entry { title: "Xbox"; value: "Hold the pair button"; order: 9 }
        Entry { title: "PlayStation"; value: "Hold Create and PS"; order: 10 }
    }
}
