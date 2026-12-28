import Foundation

// What the cloud rig is asked to do with a game's DLSS, in the words of Settings and in the
// numbers the official client sends. Foundation only, with tests in KumoriLaunchTests.

/// Which DLSS model runs: the game's own, the one NVIDIA recommends, or one of its presets.
struct DlssModel: RawRepresentable, Hashable, Codable {
    let rawValue: String

    init(rawValue: String) { self.rawValue = rawValue }

    static let game = DlssModel(rawValue: "game")
    static let recommended = DlssModel(rawValue: "recommended")

    /// The presets there are for each part of DLSS, as in NVIDIA's own app.
    static let scaling = choices("abcdefjklm")
    static let rays = choices("df")
    static let framing = choices("ab")

    private static func choices(_ presets: String) -> [DlssModel] {
        [game, recommended] + presets.map { DlssModel(rawValue: String($0)) }
    }

    var label: String {
        switch self {
        case .game: return "Game\u{2019}s choice"
        case .recommended: return "Recommended"
        default: return "Preset \(rawValue.uppercased())"
        }
    }

    /// 0 leaves it to the game, 1 is the recommended one and 2 is Preset A.
    var wire: Int {
        switch self {
        case .game: return 0
        case .recommended: return 1
        default: return rawValue.utf8.first.map { Int($0) - 97 + 2 } ?? 0
        }
    }

    /// The name of a model as the service numbers it.
    static func name(wire n: Int) -> String {
        n == 1 ? "Recommended" : "Preset \(UnicodeScalar(UInt8(clamping: 65 + n - 2)))"
    }
}

/// How large the picture is that DLSS starts from.
enum DlssQuality: String, CaseIterable {
    case game, dlaa, quality, balanced, performance, ultra, custom

    var label: String {
        switch self {
        case .game: return "Game\u{2019}s choice"
        case .dlaa: return "DLAA"
        case .quality: return "Quality"
        case .balanced: return "Balanced"
        case .performance: return "Performance"
        case .ultra: return "Ultra Performance"
        case .custom: return "Custom"
        }
    }

    var wire: Int {
        switch self {
        case .game: return 0
        case .performance: return 1
        case .balanced: return 2
        case .quality: return 3
        case .ultra: return 4
        case .dlaa: return 5
        case .custom: return 6
        }
    }

    /// What the input is shrunk to, in percent. `chosen` counts for Custom only.
    func scale(chosen: Int) -> Int {
        switch self {
        case .performance: return 50
        case .balanced: return 58
        case .quality: return 67
        case .ultra: return 33
        case .custom: return min(max(chosen, 33), 100)
        case .game, .dlaa: return 100
        }
    }

    /// The input resolutions offered with Custom, in percent.
    static let scales = [33] + Array(stride(from: 35, through: 100, by: 5))
}

/// The most frames shown for each one the game draws.
enum DlssFrames: String, CaseIterable {
    case game, x3, x4, x5, x6

    var multiplier: Int { self == .game ? 0 : Int(rawValue.dropFirst()) ?? 0 }
    var label: String { self == .game ? "Game\u{2019}s choice" : "Up to \(multiplier)x" }

    /// Whether the plan has it. A plan that doesn't say is taken to have them all.
    func allowed(_ multipliers: Set<String>) -> Bool {
        self == .game || multipliers.isEmpty || multipliers.contains("\(multiplier)X")
    }
}

/// DLSS settings the cloud rig forces on a game. Zero leaves a setting to the game.
struct DlssOverrides: Equatable {
    var srModel = 0
    var srMode = 0
    var srScale = 100
    var rrModel = 0
    var fgModel = 0
    /// 3 to 6 turns on dynamic frame generation up to that many frames. 0 leaves it off.
    var fgMultiplier = 0

    init() {}

    init(model: DlssModel, quality: DlssQuality, scale: Int, rays: DlssModel, framesModel: DlssModel, frames: DlssFrames) {
        // A quality and a multiplier each need a model to carry them out.
        srModel = model == .game && quality != .game ? 1 : model.wire
        srMode = quality.wire
        srScale = quality.scale(chosen: scale)
        rrModel = rays.wire
        fgModel = framesModel == .game && frames != .game ? 1 : framesModel.wire
        fgMultiplier = frames.multiplier
    }

    /// Nothing is overridden: the request then carries no overrides at all.
    var isDefault: Bool { srModel == 0 && rrModel == 0 && fgModel == 0 }

    var json: [String: Any] {
        let dynamic = fgModel != 0 && (3...6).contains(fgMultiplier)
        return [
            "srMode": srMode, "srModel": srModel, "srScale": srScale, "rrModel": rrModel,
            "fgMode": dynamic ? 1 : 0, "fgModel": fgModel, "fgMultiplier": dynamic ? fgMultiplier : 0,
        ]
    }
}

/// What the service says a session got of what was asked for.
struct DlssGrant: Equatable, Sendable {
    var srModel = 0, rrModel = 0, fgModel = 0
}

/// What the game does with it, as the rig says once the game uses DLSS.
struct DlssState: Equatable, Sendable {
    var scaling = false, rays = false, frames = false
    var multiplier = 0

    init(scaling: Bool = false, rays: Bool = false, frames: Bool = false, multiplier: Int = 0) {
        self.scaling = scaling
        self.rays = rays
        self.frames = frames
        self.multiplier = multiplier
    }

    /// Reads the rig's message: JSON behind a few bytes of its own, with the state as JSON text
    /// in it.
    init?(message: Data) {
        guard let from = message.firstIndex(of: UInt8(ascii: "{")), let to = message.lastIndex(of: UInt8(ascii: "}")), from < to,
              let outer = (try? JSONSerialization.jsonObject(with: Data(message[from...to]))) as? [String: Any],
              outer["messageType"] as? String == "DlssState", let text = outer["data"] as? String,
              let state = (try? JSONSerialization.jsonObject(with: Data(text.utf8))) as? [String: Any], !state.isEmpty else { return nil }
        func on(_ key: String) -> Bool { state[key] as? Bool ?? false }
        self.init(scaling: on("srOverrideActive"), rays: on("rrOverrideActive"), frames: on("fgOverrideActive"),
                  multiplier: (state["fgCurrentMultiplier"] as? NSNumber)?.intValue ?? 0)
    }
}

/// One part of DLSS in the running game, for the stats and for Settings.
struct DlssLine: Equatable, Identifiable {
    let name: String
    let value: String
    var id: String { name }

    /// Which game takes which of them is up to the service, which leaves out the rest without
    /// a word.
    static func lines(asked: DlssOverrides, granted: DlssGrant, state: DlssState?) -> [DlssLine] {
        var out: [DlssLine] = []
        var isLeftOut = false
        func add(_ name: String, _ wanted: Int, _ got: Int, _ on: Bool, times: Int = 0) {
            guard wanted != 0 || got != 0 else { return }
            guard got != 0 else { isLeftOut = true; return }
            var value = DlssModel.name(wire: got)
            // The rig only speaks up once the game uses DLSS.
            if state != nil { value += !on ? ", off" : times > 1 ? ", \(times)x" : ", on" }
            out.append(DlssLine(name: name, value: value))
        }
        add("Super Resolution", asked.srModel, granted.srModel, state?.scaling ?? false)
        add("Ray Reconstruction", asked.rrModel, granted.rrModel, state?.rays ?? false)
        add("Frame Generation", asked.fgModel, granted.fgModel, state?.frames ?? false, times: state?.multiplier ?? 0)
        if out.isEmpty, isLeftOut { out.append(DlssLine(name: "DLSS", value: "Not available")) }
        return out
    }
}
