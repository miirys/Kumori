import QtQuick
import Kumori

PanePage {
    id: page
    title: "DLSS"
    readonly property var s: App.settings
    Group {
        Entry { title: "Model"; value: Name.models[page.s.dlssModel]; chevron: true; order: 1; onClicked: page.host.choose("DLSS Model", Name.options(Name.models), () => page.s.dlssModel, v => page.s.dlssModel = v) }
        Entry { title: "Quality"; value: Name.qualities[page.s.dlssQuality]; chevron: true; order: 2; onClicked: page.host.choose("DLSS Quality", Name.options(Name.qualities), () => page.s.dlssQuality, v => page.s.dlssQuality = v) }
        Entry {
            title: "Ray Reconstruction"; value: page.s.dlssRays ? "Recommended model" : "Game's choice"; chevron: true; order: 3
            onClicked: page.host.choose(title, [{ value: false, text: "Game's choice" }, { value: true, text: "Recommended model", note: "Performance or Ultimate" }], () => page.s.dlssRays, v => page.s.dlssRays = v)
        }
        Entry {
            title: "Frame Generation"; value: Name.frames[page.s.dlssFrames]; chevron: true; order: 4
            onClicked: page.host.choose(title, Name.options(Name.frames).map(o => Object.assign(o, { note: o.value[0] === "x" ? "Ultimate, RTX 5080" : "" })), () => page.s.dlssFrames, v => page.s.dlssFrames = v)
        }
    }
}
