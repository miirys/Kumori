import QtQuick
import Kumori

Text {
    property real size: Theme.body
    property int weight: Font.Normal
    color: Theme.primary
    font.family: size >= 32 ? "Kumori Display" : "Kumori Text"
    font.pixelSize: size
    font.weight: size >= 32 && weight < Font.DemiBold ? Font.DemiBold : weight
    font.letterSpacing: size >= 60 ? -size * 0.012 : 0
    textFormat: Text.PlainText
    // Outlines drawn by the graphics card at sizes where a distance field would round corners.
    renderType: size >= 44 ? Text.CurveRendering : Text.QtRendering
    elide: Text.ElideRight
}
