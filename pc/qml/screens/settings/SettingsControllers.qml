import QtQuick
import Kumori

PanePage {
    id: page
    title: "Controllers"
    readonly property var speeds: [0.35, 0.5, 0.7, 1, 1.3, 1.6, 2]
    readonly property bool shakes: App.pads.list.some(p => p.rumble)

    Group {
        title: App.pads.count ? "Connected" : ""
        Entry { visible: App.pads.count === 0; title: "No controller connected"; detail: "Connect with USB or pair in Bluetooth settings"; told: true }
        Repeater {
            model: App.pads.list.length
            Entry {
                required property int index
                readonly property var modelData: App.pads.list[index] ?? ({ name: "", battery: -1, rumble: false, slot: -1 })
                title: modelData.name
                icon: "game-controller"
                detail: modelData.battery >= 0 ? modelData.battery + "% battery" : ""
                told: !modelData.rumble || modelData.slot < 0 || App.settings.vibration === 0
                value: told ? "" : "Identify"
                onClicked: if (!told) App.pads.shake(modelData.slot)
            }
        }
    }
    Group {
        title: "Tests"
        visible: App.pads.count > 0
        Entry { title: "Input test"; chevron: true; onClicked: page.host.open("SettingsInput.qml", {}) }
        Entry { visible: page.shakes; title: "Haptics test"; chevron: true; onClicked: page.host.open("SettingsHaptics.qml", {}) }
    }
    Group {
        title: "Controls"
        Entry {
            title: "Stick dead zone"; detail: "Raise it if the camera drifts by itself"; value: Name.percent(App.settings.deadZone); picks: true
            onClicked: page.host.choose(title, [0, 5, 10, 15, 20, 25].map(n => ({ value: n, text: Name.percent(n), note: n === 10 ? "Default" : "" })), () => App.settings.deadZone, v => App.settings.deadZone = v)
        }
        Entry {
            title: "Vibration"; value: Name.vibration[App.settings.vibration] ?? "Full"; picks: true
            onClicked: page.host.choose(title, [100, 50, 0].map(n => ({ value: n, text: Name.vibration[n] })), () => App.settings.vibration, v => App.settings.vibration = v)
        }
        Entry { visible: page.shakes; title: "Menu haptics"; detail: "Feel a tap when you move through menus"; toggles: true; on: App.settings.menuHaptics; onClicked: App.settings.menuHaptics = !App.settings.menuHaptics }
        Entry {
            title: "Mouse mode speed"; value: Math.round(App.settings.mouseSpeed * 100) + "%"; picks: true
            onClicked: page.host.choose(title, page.speeds.map(v => ({ value: v, text: Math.round(v * 100) + "%", note: v === 1 ? "Default" : "" })), () => page.speeds.find(v => Math.abs(v - App.settings.mouseSpeed) < 0.01) ?? 1, v => App.settings.mouseSpeed = v)
        }
    }
    Group {
        title: "In a game"
        Entry { title: "Kumori menu"; value: "Hold Menu"; told: true }
        Entry { title: "Mouse mode"; value: "Click both sticks"; told: true }
    }
    Group {
        title: "Pair a controller"
        Entry { title: "Xbox"; value: "Hold the pair button"; told: true }
        Entry { title: "PlayStation"; value: "Hold Create and PS"; told: true }
    }
}
