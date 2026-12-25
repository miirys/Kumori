import QtQuick
import Kumori

Text {
    property string name
    property real size: 34
    text: name ? App.icon(name) : ""
    color: Theme.primary
    font.family: name ? App.iconFont(name) : ""
    font.pixelSize: size
    width: size
    height: size
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter
    Accessible.ignored: true
}
