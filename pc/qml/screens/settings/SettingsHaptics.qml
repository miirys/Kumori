import QtQuick
import Kumori

PanePage {
    id: page
    title: "Haptics test"
    property int strength: 60
    property string motors: "both"
    property bool keeps: false
    readonly property bool available: App.pads.list.some(p => p.rumble)
    readonly property bool ready: current && host.current && visible && available && Qt.application.state === Qt.ApplicationActive
    onReadyChanged: if (!ready) App.pads.calm()

    function buzz() {
        if (ready) App.pads.buzz(motors === "light" ? 0 : strength / 100, motors === "heavy" ? 0 : strength / 100, keeps);
    }

    Group {
        visible: !page.available
        Entry { title: "Haptics unavailable"; detail: "Connect a controller that supports vibration"; told: true }
    }
    Group {
        visible: page.available
        Entry {
            title: "Strength"
            value: page.strength + "%"
            picks: true
            onClicked: page.host.choose(title, [20, 40, 60, 80, 100].map(n => ({ value: n, text: n + "%" })), () => page.strength, v => {
                page.strength = v;
                if (App.pads.shaking) page.buzz();
            })
        }
        Entry {
            readonly property var kinds: ({ both: "Both", light: "Light", heavy: "Heavy" })
            title: "Motors"
            value: kinds[page.motors]
            picks: true
            onClicked: page.host.choose(title, Object.keys(kinds).map(k => ({ value: k, text: kinds[k] })), () => page.motors, v => {
                page.motors = v;
                if (App.pads.shaking) page.buzz();
            })
        }
        Entry {
            title: "Continuous vibration"
            detail: "Stops when you leave this page"
            toggles: true
            on: page.keeps
            onClicked: {
                page.keeps = !page.keeps;
                if (!page.keeps) App.pads.calm();
            }
        }
    }
    Group {
        visible: page.available
        Entry {
            title: App.pads.shaking ? "Stop" : "Vibrate"
            icon: App.pads.shaking ? "stop" : "play"
            onClicked: App.pads.shaking ? App.pads.calm() : page.buzz()
        }
    }
}
