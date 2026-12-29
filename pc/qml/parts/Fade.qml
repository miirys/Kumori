import QtQuick
import Kumori

// Something that is there or not, fading between the two and gone from memory when it is not.
Item {
    id: fade
    property bool on: false
    property bool held: false // stays as it is while it takes its own leave
    property alias sourceComponent: loader.sourceComponent
    property alias item: loader.item
    property int span: 250
    property bool unseen: false // what holds it cannot be seen, and does the fading
    opacity: on || held ? 1 : 0
    visible: opacity > 0
    enabled: on
    Behavior on opacity { enabled: !fade.unseen; NumberAnimation { duration: App.reduced ? 90 : fade.span; easing.type: Easing.InOutQuad } }
    Loader { id: loader; anchors.fill: parent; active: fade.on || fade.held || fade.opacity > 0 }
}
