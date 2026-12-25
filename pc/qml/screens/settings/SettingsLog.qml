import QtQuick
import Kumori

PanePage {
    id: page
    title: "Launch Log"
    Group {
        Repeater {
            model: App.player.trace
            Entry { required property string modelData; required property int index; title: modelData; order: index }
        }
    }
    Action { x: 0; text: "Copy"; icon: "copy"; onClicked: App.copy(App.player.trace.join("\n")) }
}
