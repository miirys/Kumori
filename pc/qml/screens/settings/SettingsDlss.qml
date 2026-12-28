import QtQuick
import Kumori

PanePage {
    id: page
    title: "DLSS"
    readonly property var s: App.settings
    Group {
        title: "Super Resolution"
        Entry { title: "Model"; value: Name.preset(page.s.dlssModel); picks: true; onClicked: page.host.choose("Super Resolution Model", Name.presets(Name.scaling), () => page.s.dlssModel, v => page.s.dlssModel = v) }
        Entry { title: "Quality"; value: Name.qualities[page.s.dlssQuality]; picks: true; onClicked: page.host.choose("DLSS Quality", Name.options(Name.qualities), () => page.s.dlssQuality, v => page.s.dlssQuality = v) }
        Fold {
            open: page.s.dlssQuality === "custom"
            Slide {
                width: parent.width; below: true
                title: "Input Resolution"; said: Name.percent(page.s.dlssScale); label: title + ", " + said
                from: 33; to: 100; stride: 5
                value: page.s.dlssScale
                onMoved: v => page.s.dlssScale = v
            }
        }
    }
    Group {
        title: "Ray Reconstruction"
        Entry { title: "Model"; value: Name.preset(page.s.dlssRays); picks: true; onClicked: page.host.choose("Ray Reconstruction Model", Name.presets(Name.rays), () => page.s.dlssRays, v => page.s.dlssRays = v) }
    }
    Group {
        title: "Frame Generation"
        Entry { title: "Model"; value: Name.preset(page.s.dlssFramesModel); picks: true; onClicked: page.host.choose("Frame Generation Model", Name.presets(Name.framing), () => page.s.dlssFramesModel, v => page.s.dlssFramesModel = v) }
        Entry { title: "Multiplier"; value: Name.frames[page.s.dlssFrames]; picks: true; onClicked: page.host.choose("Frame Generation Multiplier", Name.options(Name.frames).map(o => App.player.framesAllowed(o.value) ? o : Object.assign(o, { can: false, note: "Not in your plan" })), () => page.s.dlssFrames, v => page.s.dlssFrames = v) }
    }
    // What has come of it in the game that is on, by the rig's own word.
    Group {
        visible: App.player.active && App.player.dlss.length > 0
        title: "In This Game"
        Repeater {
            model: App.player.dlss
            Entry { required property var modelData; told: true; title: modelData.name; value: modelData.value }
        }
    }
}
