import QtQuick
import Kumori

PanePage {
    id: page
    title: "DLSS"
    readonly property var s: App.settings
    readonly property string plan: App.model.plan + App.model.tier // what the plan allows is asked again with it
    readonly property string locked: { plan; return App.player.lockedNote(); }
    readonly property bool scales: { plan; return App.player.scalingAllowed(); }
    readonly property bool rays: { plan; return App.player.raysAllowed(); }
    readonly property bool frames: { plan; return App.player.framingAllowed(); }
    Group {
        title: "Super Resolution"
        Entry { title: "Model"; enabled: page.scales; detail: enabled ? "" : page.locked; value: Name.preset(enabled ? page.s.dlssModel : "game"); picks: true; onClicked: page.host.choose("Super Resolution Model", Name.presets(Name.scaling), () => page.s.dlssModel, v => page.s.dlssModel = v) }
        Entry { title: "Quality"; enabled: page.scales; detail: enabled ? "" : page.locked; value: Name.qualities[enabled ? page.s.dlssQuality : "game"]; picks: true; onClicked: page.host.choose("DLSS Quality", Name.options(Name.qualities), () => page.s.dlssQuality, v => page.s.dlssQuality = v) }
        Fold {
            open: page.scales && page.s.dlssQuality === "custom"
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
        Entry { title: "Model"; enabled: page.rays; detail: enabled ? "" : page.locked; value: Name.preset(enabled ? page.s.dlssRays : "game"); picks: true; onClicked: page.host.choose("Ray Reconstruction Model", Name.presets(Name.rays), () => page.s.dlssRays, v => page.s.dlssRays = v) }
    }
    Group {
        title: "Frame Generation"
        Entry { title: "Model"; enabled: page.frames; detail: enabled ? "" : page.locked; value: Name.preset(enabled ? page.s.dlssFramesModel : "game"); picks: true; onClicked: page.host.choose("Frame Generation Model", Name.presets(Name.framing), () => page.s.dlssFramesModel, v => page.s.dlssFramesModel = v) }
        Entry { title: "Multiplier"; enabled: page.frames; detail: enabled ? "" : page.locked; value: Name.frames[enabled ? page.s.dlssFrames : "game"]; picks: true; onClicked: page.host.choose("Frame Generation Multiplier", Name.options(Name.frames).map(o => App.player.framesAllowed(o.value) ? o : Object.assign(o, { can: false, note: page.locked })), () => page.s.dlssFrames, v => page.s.dlssFrames = v) }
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
