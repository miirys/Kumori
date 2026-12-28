import QtQuick
import Kumori

PanePage {
    id: page
    title: "Controllers"
    readonly property var speeds: [0.35, 0.5, 0.7, 1, 1.3, 1.6, 2]
    Component.onCompleted: App.pads.watch(true)
    Component.onDestruction: { App.pads.testing = false; App.pads.calm(); App.pads.watch(false); }
    readonly property bool shakes: App.pads.list.some(p => p.rumble)
    property real leaving: 0
    property int strength: 60
    property string motors: "both"
    property bool keeps: false
    function buzz() { App.pads.buzz(motors === "light" ? 0 : strength / 100, motors === "heavy" ? 0 : strength / 100, keeps); }
    function again() { if (App.pads.shaking) buzz(); }
    Connections { target: App.pads; function onLeaving(part) { page.leaving = part; } }
    Connections { target: Qt.application; function onStateChanged() { if (Qt.application.state !== Qt.ApplicationActive) { App.pads.testing = false; App.pads.calm(); } } }

    Group {
        title: "Connected"
        Entry { visible: App.pads.count === 0; title: "No controller connected"; told: true }
        Repeater {
            model: App.pads.list.length
            Entry {
                required property int index
                readonly property var modelData: App.pads.list[index] ?? ({ name: "", battery: -1, rumble: false, slot: -1 })
                title: modelData.name
                icon: "game-controller"
                value: modelData.battery >= 0 ? modelData.battery + "%" : ""
                told: !modelData.rumble || modelData.slot < 0 || App.settings.vibration === 0
                detail: told ? "" : "Press to make it shake"
                onClicked: if (!told) App.pads.shake(modelData.slot)
            }
        }
    }
    Group {
        title: "Input Test"
        visible: App.pads.count > 0
        InputPicture {}
        Entry {
            title: App.pads.testing ? "Hold B to Finish" : "Start Test"
            detail: App.pads.testing ? "Everything you press only shows up here" : "Try every button without moving around the menu"
            value: App.pads.testing && page.leaving > 0 ? Math.round(page.leaving * 100) + "%" : ""
            onClicked: App.pads.testing = !App.pads.testing
        }
    }
    Group {
        title: "Haptics Test"
        visible: page.shakes
        Entry {
            title: "Strength"; value: page.strength + "%"; picks: true
            onClicked: page.host.choose(title, [20, 40, 60, 80, 100].map(n => ({ value: n, text: n + "%" })), () => page.strength, v => { page.strength = v; page.again(); })
        }
        Entry {
            readonly property var kinds: ({ both: "Both", light: "Light", heavy: "Heavy" })
            title: "Motors"; value: kinds[page.motors]; picks: true
            onClicked: page.host.choose(title, ["both", "light", "heavy"].map(k => ({ value: k, text: kinds[k] })), () => page.motors, v => { page.motors = v; page.again(); })
        }
        Entry { title: "Keep Vibrating"; detail: "Goes on until you stop it"; toggles: true; on: page.keeps; onClicked: { page.keeps = !page.keeps; if (!page.keeps) App.pads.calm(); } }
        Entry { title: App.pads.shaking ? "Stop" : "Vibrate"; onClicked: App.pads.shaking ? App.pads.calm() : page.buzz() }
    }
    Group {
        title: "Feel"
        Entry {
            title: "Stick Dead Zone"; detail: "Raise it if the camera drifts by itself"; value: Name.percent(App.settings.deadZone); picks: true
            onClicked: page.host.choose(title, [0, 5, 10, 15, 20, 25].map(n => ({ value: n, text: Name.percent(n), note: n === 10 ? "Default" : "" })), () => App.settings.deadZone, v => App.settings.deadZone = v)
        }
        Entry {
            title: "Vibration"; value: Name.vibration[App.settings.vibration] ?? "Full"; picks: true
            onClicked: page.host.choose(title, [100, 50, 0].map(n => ({ value: n, text: Name.vibration[n] })), () => App.settings.vibration, v => App.settings.vibration = v)
        }
        Entry { visible: page.shakes; title: "Menu Haptics"; detail: "Small taps as you move around with a controller"; toggles: true; on: App.settings.menuHaptics; onClicked: App.settings.menuHaptics = !App.settings.menuHaptics }
        Entry {
            title: "Mouse Mode Speed"; value: Math.round(App.settings.mouseSpeed * 100) + "%"; picks: true
            onClicked: page.host.choose(title, page.speeds.map(v => ({ value: v, text: Math.round(v * 100) + "%", note: v === 1 ? "Default" : "" })), () => page.speeds.find(v => Math.abs(v - App.settings.mouseSpeed) < 0.01) ?? 1, v => App.settings.mouseSpeed = v)
        }
    }
    Group {
        title: "In a Game"
        Entry { title: "Kumori Menu"; value: "Hold Menu"; told: true }
        Entry { title: "Mouse Mode"; value: "Click both sticks"; told: true }
    }
    Group {
        title: "Pair"
        Entry { title: "Xbox"; value: "Hold the pair button"; told: true }
        Entry { title: "PlayStation"; value: "Hold Create and PS"; told: true }
    }
}
