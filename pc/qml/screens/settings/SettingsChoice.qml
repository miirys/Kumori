import QtQuick
import Kumori

// A list of choices with a check on the one in use. Choosing keeps the list open, so it is seen
// to have taken.
PanePage {
    id: page
    property var options: []
    property var read
    property var write
    readonly property var value: read ? read() : null
    Group {
        Repeater {
            model: page.options.length
            Entry {
                required property int index
                readonly property var option: page.options[index]
                title: option.text
                note: option.note ?? ""
                enabled: option.can !== false
                choice: true
                checked: option.value === page.value
                landing: checked
                order: index + 1
                Accessible.role: Accessible.RadioButton
                Accessible.checked: checked
                onClicked: page.write(option.value)
            }
        }
    }
}
