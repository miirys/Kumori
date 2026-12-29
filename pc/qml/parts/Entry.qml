import QtQuick
import Kumori

// A row in Settings: a title and what it is set to, or a switch. It has no ground of its own, only
// that of its group, and the list's highlight glides over it.
Press {
    id: entry
    property string icon
    property string value
    property string detail
    property string note          // beside a choice: why it can't be had, or a word about it
    property bool chevron: false  // goes on to another page
    property bool picks: false    // opens a menu of choices
    property bool mono: false
    property bool toggles: false
    property bool on: false
    property bool told: false     // says something and does nothing
    default property alias extra: more.data
    readonly property bool glides: !told
    property bool danger: false
    readonly property color ink: danger ? Theme.mix(Theme.primary, Theme.danger, near.value) : Theme.primary
    property color soft: Theme.tertiary // its value; lighter on glass, which may lie over anything
    readonly property color inkSoft: Theme.mix(soft, Theme.secondary, near.value)
    Spring { id: near; to: entry.lit || entry.marked ? 1 : 0; response: App.reduced ? 0.09 : 0.24; damping: 1 }

    label: title.text + (toggles ? on ? ", On" : ", Off" : "") + (value ? ", " + value : "") + (detail ? ", " + detail : "")
    property alias title: title.text
    activeFocusOnTab: !told
    followsPointer: !told
    width: parent ? parent.width : 0
    implicitHeight: Math.max(76, line.height + 24 + (more.height > 0 ? more.height + 14 : 0))
    height: implicitHeight
    z: lit ? 1 : 0
    // A page on its way out is disabled as a whole. That neither greys its rows nor wakes the grey ones,
    // which used to turn white for a frame or two as their page left.
    property bool grey: false
    function look() { if (!parent || parent.enabled) grey = !enabled; }
    onEnabledChanged: look()
    Connections { target: entry.parent; function onEnabledChanged() { entry.look(); } }
    opacity: grey ? 0.38 : 1
    scale: App.reduced || toggles ? 1 : 1 - 0.012 * push.value

    // A new value comes up into its place. One that only tells changes too often for that.
    // One chosen from a list stays where it is, since the glass moves there: it takes the old one's
    // place once that has come over it.
    onValueChanged: {
        if (set && !told && value !== "") {
            before = list ? shown : "";
            if (list) turned.snap(0);
            else { fresh.snap(0.25); fresh.to = 1; }
        }
        shown = value;
    }
    property bool set: false
    property var list: null       // the one that is open on it, until its glass is gone
    property string shown
    property string before
    readonly property alias middle: line
    Component.onCompleted: { look(); shown = value; set = true; }
    Spring { id: turned; to: !entry.list || entry.list.covers ? 1 : 0; response: App.reduced ? 0.09 : 0.16; damping: 1; onMovingChanged: if (!moving && to === 1) entry.before = "" }
    Spring { id: fresh; to: 1; response: 0.34; damping: 0.8 }
    Spring { id: push; to: entry.pressed && entry.lit ? 1 : 0; response: 0.2; damping: 1 }

    Item {
        id: line
        x: 28
        y: more.height > 0 ? 14 : (entry.height - height) / 2
        width: parent.width - 56
        height: Math.max(names.height, 52)
        Icon {
            id: symbol
            visible: name !== ""
            name: entry.icon
            size: 34
            color: entry.ink
            anchors.verticalCenter: parent.verticalCenter
        }
        Column {
            id: names
            x: entry.icon ? 60 : 0
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, parent.width - x - ending.width - 24)
            spacing: 2
            Words { id: title; width: parent.width; color: entry.ink; weight: Font.Medium }
            Words { visible: text !== ""; width: parent.width; text: entry.detail; size: Theme.detail; color: entry.inkSoft }
        }
        Row {
            id: ending
            parent: entry.list?.lifted ?? line // the glass goes behind its words, and not over them
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14
            Item {
                visible: entry.value !== ""
                width: Math.max(now.width, entry.before ? old.width : 0)
                height: now.height
                anchors.verticalCenter: parent.verticalCenter
                Words {
                    id: now
                    anchors.right: parent.right
                    width: Math.min(implicitWidth, line.width * 0.6)
                    color: entry.inkSoft
                    elide: Text.ElideMiddle
                    font.features: ({ "tnum": 1 })
                    text: entry.value
                    opacity: entry.before ? Math.max(0, Math.min(1, (turned.value - 0.15) / 0.6)) : Math.max(0, Math.min(1, fresh.value))
                    transform: Translate { y: App.reduced ? 0 : 14 * (1 - fresh.value) }
                }
                Words {
                    id: old
                    anchors.right: parent.right
                    width: Math.min(implicitWidth, line.width * 0.6)
                    color: entry.inkSoft
                    elide: Text.ElideMiddle
                    font.features: ({ "tnum": 1 })
                    visible: text !== ""
                    text: entry.before
                    opacity: Math.max(0, 1 - 2.2 * turned.value) // gone early, so that the two are hardly seen together
                }
            }
            Words { visible: text !== ""; text: entry.note; size: Theme.caption; color: entry.inkSoft; anchors.verticalCenter: parent.verticalCenter }
            Toggle {
                visible: entry.toggles
                on: entry.on
                anchors.verticalCenter: parent.verticalCenter
                scale: App.reduced ? 1 : 1 - 0.06 * push.value
            }
            Icon { visible: entry.chevron || entry.picks; name: entry.picks ? "caret-down" : "caret-right"; size: 22; color: entry.inkSoft; anchors.verticalCenter: parent.verticalCenter }
        }
    }
    Item { id: more; x: 28; width: parent.width - 56; anchors.top: line.bottom; anchors.topMargin: 10; height: childrenRect.height }
}
