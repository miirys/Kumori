import QtQuick
import Kumori

// One filter of the profile in use: its name and a switch, and under them, once it is opened, what
// it can be set to. It is there for every kind there is and only shows for those in the profile, so
// adding one, removing one and going to another profile are all the same movement.
Fold {
    id: filter
    property var kind
    property var now: null          // as it is in the profile, or null
    property var last: null         // as it was, while it closes
    property bool wide: false       // what it can be set to is showing
    signal turned()                 // its name was pressed
    signal removed()
    readonly property alias row: row
    readonly property bool on: last?.on ?? false
    onNowChanged: if (now) last = now
    Component.onCompleted: if (now) last = now

    open: now !== null
    Behavior on strength { NumberAnimation { duration: 140 } }
    full: row.height + inner.height
    rests: row.height + inner.goal

    // By what it is counted in, with a sign where it goes both ways.
    function said(s, v) {
        const digits = s.step >= 1 ? 0 : s.step >= 0.1 ? 1 : 2;
        const much = Math.abs(v).toLocaleString(Qt.locale(), "f", digits);
        const unit = s.unit ?? "";
        return (v < 0 ? "\u2212" : s.from < 0 && v > 0 ? "+" : "") + much + (unit === "" || unit === "%" || unit === "\u00b0" ? unit : " " + unit);
    }

    Press {
        id: row
        width: parent.width - knob.width
        height: 66
        readonly property bool glides: true
        label: (filter.kind.title ?? "") + (filter.wide ? ", Open" : "")
        onClicked: filter.turned()
        Keys.onRightPressed: knob.forceActiveFocus(Qt.OtherFocusReason)
        Words { id: called; x: 28; width: Math.min(implicitWidth, parent.width - 28 - 40); anchors.verticalCenter: parent.verticalCenter; text: filter.kind.title; weight: Font.Medium; opacity: filter.on ? 1 : 0.55; Behavior on opacity { NumberAnimation { duration: 140 } } }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            x: called.x + called.width + 12
            name: "caret-down"
            size: 20
            color: "#c4c4c4"
            rotation: 180 * way.value
            Spring { id: way; to: filter.wide ? 1 : 0; response: App.reduced ? 0.09 : 0.36; damping: 0.8 }
        }
    }
    Press {
        id: knob
        x: row.width
        width: 104
        height: row.height
        readonly property bool glides: true
        label: filter.kind.title + (filter.on ? ", On" : ", Off")
        Accessible.role: Accessible.CheckBox
        Accessible.checked: filter.on
        onClicked: App.filters.setFilterOn(filter.kind.id, !filter.on)
        Keys.onLeftPressed: row.forceActiveFocus(Qt.OtherFocusReason)
        Toggle { x: parent.width - 28 - width; anchors.verticalCenter: parent.verticalCenter; on: filter.on; held: knob.pressed }
    }
    Fold {
        id: inner
        y: row.height
        open: filter.wide && filter.open
        full: 90 * (filter.kind.sliders ?? []).length + 74
        Loader {
            width: parent.width
            active: inner.visible
            sourceComponent: Column {
                Repeater {
                    model: filter.kind.sliders
                    Slide {
                        id: slide
                        required property var modelData
                        readonly property bool hue: modelData.look === "hue"
                        width: parent.width
                        height: 90
                        below: true
                        soft: "#dedede"
                        textSize: Theme.caption
                        opacity: filter.on ? 1 : 0.55
                        title: modelData.title
                        said: filter.said(modelData, value)
                        label: title + ", " + said
                        from: modelData.from; to: modelData.to; step: modelData.step
                        stride: Math.max(1, Math.round((to - from) / step / 40)) * step
                        rest: modelData.rest ?? from
                        value: filter.last?.values[modelData.id] ?? modelData.start ?? rest
                        tone: hue ? v => Qt.hsva((((to - from === 360 ? v / 360 : (v - from) / (to - from)) % 1) + 1) % 1, 0.62, 0.92, 1) : null
                        // One that is off comes on when it is turned: nothing would be seen of it otherwise.
                        onMoved: v => { if (!filter.on) App.filters.setFilterOn(filter.kind.id, true); App.filters.set(filter.kind.id, modelData.id, v); }
                    }
                }
                Item {
                    width: parent.width
                    height: 74
                    Quiet { id: reset; text: "Reset"; label: "Reset " + filter.kind.title; onClicked: App.filters.reset(filter.kind.id); Keys.onRightPressed: remove.forceActiveFocus(Qt.OtherFocusReason) }
                    Quiet { id: remove; x: parent.width - width; text: "Remove"; label: "Remove " + filter.kind.title; onClicked: filter.removed(); Keys.onLeftPressed: reset.forceActiveFocus(Qt.OtherFocusReason) }
                }
            }
        }
    }

    component Quiet: Press {
        id: quiet
        property alias text: words.text
        readonly property bool glides: true
        width: words.implicitWidth + 56
        height: 60
        Words { id: words; anchors.centerIn: parent; size: Theme.detail; weight: Font.DemiBold; color: Theme.mix(Qt.color("#c4c4c4"), Theme.primary, near.value) }
        Spring { id: near; to: quiet.lit || quiet.marked ? 1 : 0; response: App.reduced ? 0.09 : 0.24; damping: 1 }
    }
}
