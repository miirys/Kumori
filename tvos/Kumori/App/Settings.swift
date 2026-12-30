import Foundation
import UIKit

enum Resolution: Int, CaseIterable {
    case uhd = 2160, qhd = 1440, fhd = 1080, hd = 720

    var width: Int {
        switch self {
        case .uhd: return 3840
        case .qhd: return 2560
        case .fhd: return 1920
        case .hd: return 1280
        }
    }

    var height: Int { rawValue }

    var label: String { self == .uhd ? "4K" : "\(rawValue)p" }
}

struct StreamMode: Hashable, Identifiable {
    var resolution: Resolution
    var fps: Int

    static let rates = [60, 120]

    var id: String { "\(resolution.rawValue)@\(fps)" }

    var width: Int { resolution.width }
    var height: Int { resolution.height }
    var label: String { "\(resolution.label) at \(fps) fps" }

    /// The mode nearest to a picture of this height and rate.
    static func closest(height: Int, fps: Int) -> StreamMode {
        let r = Resolution.allCases.min { abs($0.height - height) < abs($1.height - height) } ?? .fhd
        return StreamMode(resolution: r, fps: fps > 90 ? 120 : 60)
    }
}

enum CodecChoice: String, CaseIterable {
    case auto = "AUTO", av1 = "AV1", hevc = "H265", h264 = "H264"

    /// The name for the codec a stream reports ("H265", "HEVC", "AV1").
    static func name(_ raw: String) -> String {
        switch raw.uppercased() {
        case "H265", "HEVC": return CodecChoice.hevc.label
        case "H264", "AVC", "H.264": return CodecChoice.h264.label
        default: return raw
        }
    }

    var label: String {
        switch self {
        case .auto: return "Automatic"
        case .av1: return "AV1"
        case .hevc: return "HEVC (H.265)"
        case .h264: return "H.264"
        }
    }
}

/// Which surround layout to ask the rig for. GeForce NOW offers stereo, 5.1 and 7.1, with
/// no separate 5.1.2 (Atmos height) layout, so a player who doesn't want 7.1 can
/// pin it to 5.1 or stereo here. Automatic takes the most the HDMI audio route reports.
enum AudioLayout: String, CaseIterable {
    case auto, stereo, surround51, surround71

    var label: String {
        switch self {
        case .auto: return "Automatic"
        case .stereo: return "Stereo"
        case .surround51: return "5.1 surround"
        case .surround71: return "7.1 surround"
        }
    }

    /// The channel count to ask for, never more than the audio route carries.
    func channels(carried: Int) -> Int {
        switch self {
        case .auto: return carried
        case .stereo: return 2
        case .surround51: return min(6, carried)
        case .surround71: return min(8, carried)
        }
    }
}

enum StatsCorner: String, CaseIterable {
    case topRight, topLeft, bottomRight, bottomLeft

    var label: String {
        switch self {
        case .topRight: return "Top right"
        case .topLeft: return "Top left"
        case .bottomRight: return "Bottom right"
        case .bottomLeft: return "Bottom left"
        }
    }

    var left: Bool { self == .topLeft || self == .bottomLeft }
    var low: Bool { self == .bottomRight || self == .bottomLeft }
}

extension CaseIterable where Self: Equatable {
    /// The case after this one, wrapping round.
    var next: Self {
        let all = Array(Self.allCases)
        return all[((all.firstIndex(of: self) ?? 0) + 1) % all.count]
    }
}

/// What the player chose, kept between launches.
final class Settings: ObservableObject {
    private let store = UserDefaults.standard

    /// What Settings offers. 0 is Automatic.
    static let bitrates = [0, 12, 15, 20, 30, 40, 50, 60, 75, 90, 100]

    @Published var mode: StreamMode { didSet { store.set(mode.resolution.rawValue, forKey: "resolution"); store.set(mode.fps, forKey: "fps") } }
    /// The bitrate picked in Settings, or 0 for Automatic: each mode's own balanced rate.
    @Published var bitrateChoice: Int {
        didSet { if bitrateChoice > 0 { store.set(bitrateChoice, forKey: "bitrate") } else { store.removeObject(forKey: "bitrate") } }
    }
    var bitrateChosen: Bool { bitrateChoice > 0 }
    /// The most to ask for where a number is needed: the one picked, else 50.
    var bitrateMbps: Int {
        get { bitrateChosen ? bitrateChoice : 50 }
        set { bitrateChoice = newValue }
    }
    static func bitrateLabel(_ mbps: Int) -> String { mbps > 0 ? "\(mbps) Mbps" : "Automatic" }
    @Published var codec: CodecChoice { didSet { store.set(codec.rawValue, forKey: "codec") } }
    /// Name of the chosen server location, or empty for automatic.
    @Published var region: String { didSet { store.set(region, forKey: "region") } }
    @Published var showStats: Bool { didSet { store.set(showStats, forKey: "stats") } }
    /// When stats show: one line, or every number.
    @Published var statsDetailed: Bool { didSet { store.set(statsDetailed, forKey: "statsDetailed") } }

    /// Minutes without controller input before a stream's cloud session is ended, 0 for never.
    @Published var idleMinutes: Int { didSet { store.set(idleMinutes, forKey: "idleMinutes") } }

    /// Whether a game keeps what was changed in its own settings for next time. Off, every
    /// session starts with the settings NVIDIA recommends for it.
    @Published var saveGameSettings: Bool { didSet { store.set(saveGameSettings, forKey: "saveGameSettings") } }

    /// How strongly controllers rumble, as a percentage: full, half or off.
    @Published var vibration: Int { didSet { store.set(vibration, forKey: "vibration") } }
    static let vibrations = [(100, "Full"), (50, "Half"), (0, "Off")]

    /// How far a stick moves before the game feels it, as a percentage of its travel.
    @Published var deadZone: Int { didSet { store.set(deadZone, forKey: "deadZone") } }
    static let deadZones = [0, 5, 10, 15, 20, 25]

    /// Where on the picture the stats stand.
    @Published var statsCorner: StatsCorner { didSet { store.set(statsCorner.rawValue, forKey: "statsCorner") } }

    /// The filters over the picture and their profiles, as `FilterBook` writes them down.
    var filters: Data? {
        get { store.data(forKey: "filters") }
        set { store.set(newValue, forKey: "filters") }
    }

    /// The store each game launches from, by game id, when it is on more than one and the
    /// player picked one on the game page.
    @Published var storeChoice: [String: String] { didSet { store.set(storeChoice, forKey: "storeChoice") } }

    /// The variant a launch of `g` uses: the one picked on the game page, else the account's.
    func variant(for g: Game) -> Variant? {
        if let id = storeChoice[g.id], let v = g.variants.first(where: { $0.id == id }) { return v }
        return g.launchVariant
    }

    /// Steps `g` to its next store, wrapping round.
    func cycleStore(for g: Game) {
        guard g.variants.count > 1 else { return }
        let i = g.variants.firstIndex(where: { $0.id == variant(for: g)?.id }) ?? 0
        storeChoice[g.id] = g.variants[(i + 1) % g.variants.count].id
    }

    /// Which surround layout to ask the rig for.
    @Published var audioLayout: AudioLayout { didSet { store.set(audioLayout.rawValue, forKey: "audioLayout") } }

    /// How fast the left stick moves the pointer in mouse mode, as a multiple of the default.
    @Published var mouseSensitivity: Double { didSet { store.set(mouseSensitivity, forKey: "mouseSensitivity") } }

    /// The sensitivities the picker steps through, as multiples of the default pointer speed.
    static let mouseSensitivities: [Double] = [0.35, 0.5, 0.7, 1.0, 1.3, 1.6, 2.0]

    /// Whether the background matches the game being looked at. Off, two soft lights wander there.
    @Published var dynamicBackground: Bool { didSet { store.set(dynamicBackground, forKey: "dynamicBackground") } }

    /// The picture each account goes by here, as an artwork address by user id. Kept on this
    /// Apple TV only: NVIDIA has none.
    @Published var portraits: [String: String] { didSet { store.set(portraits, forKey: "portraits") } }

    /// The mouse sensitivity as a percentage of the default, e.g. "70%".
    var mouseSensitivityLabel: String { "\(Int((mouseSensitivity * 100).rounded()))%" }

    /// Steps to the next sensitivity, wrapping round.
    func cycleMouseSensitivity() {
        let all = Self.mouseSensitivities
        let i = all.firstIndex(of: mouseSensitivity) ?? all.firstIndex(of: 1.0) ?? 0
        mouseSensitivity = all[(i + 1) % all.count]
    }

    /// "Off", "Compact" or "Detailed".
    var statsLabel: String { !showStats ? "Off" : statsDetailed ? "Detailed" : "Compact" }

    /// Off, then compact, then detailed, then off again.
    func cycleStats() {
        if !showStats {
            statsDetailed = false
            showStats = true
        } else if !statsDetailed {
            statsDetailed = true
        } else {
            showStats = false
        }
    }
    @Published var dlssModel: DlssModel { didSet { store.set(dlssModel.rawValue, forKey: "dlssModel") } }
    /// A quality of one's own needs models to carry it out, so those left to the game become
    /// NVIDIA's recommended ones.
    @Published var dlssQuality: DlssQuality {
        didSet {
            store.set(dlssQuality.rawValue, forKey: "dlssQuality")
            guard dlssQuality != .game else { return }
            if dlssModel == .game { dlssModel = .recommended }
            if dlssRays == .game { dlssRays = .recommended }
        }
    }
    /// The input resolution with the Custom quality, in percent.
    @Published var dlssScale: Int { didSet { store.set(dlssScale, forKey: "dlssScale") } }
    @Published var dlssRays: DlssModel { didSet { store.set(dlssRays.rawValue, forKey: "dlssRaysModel") } }
    /// A frame generation model left to the game leaves the number of frames to it too.
    @Published var dlssFramesModel: DlssModel {
        didSet {
            store.set(dlssFramesModel.rawValue, forKey: "dlssFramesModel")
            if dlssFramesModel == .game, dlssFrames != .game { dlssFrames = .game }
        }
    }
    @Published var dlssFrames: DlssFrames {
        didSet {
            store.set(dlssFrames.rawValue, forKey: "dlssFrames")
            if dlssFrames != .game, dlssFramesModel == .game { dlssFramesModel = .recommended }
        }
    }

    /// What the next new session asks the rig to force.
    var dlss: DlssOverrides {
        DlssOverrides(model: dlssModel, quality: dlssQuality, scale: dlssScale, rays: dlssRays, framesModel: dlssFramesModel, frames: dlssFrames)
    }

    /// Has the rig mark what the game draws on top of its picture and encode that finer.
    @Published var finerHud: Bool { didSet { store.set(finerHud, forKey: "finerHud") } }
    @Published var reflex: Bool { didSet { store.set(reflex, forKey: "reflex") } }

    /// The modes and profiles, by name.
    @Published private(set) var profiles: StreamProfiles {
        didSet { if let data = try? JSONEncoder().encode(profiles) { store.set(data, forKey: "streamProfiles") } }
    }

    var streamValues: StreamValues {
        StreamValues(lines: mode.height, fps: mode.fps, bitrate: bitrateChoice, codec: codec.rawValue, finerHud: finerHud, reflex: reflex)
    }
    var streamName: StreamName { profiles.name(for: streamValues) }
    var streamNames: [StreamName] { profiles.choices(for: streamValues) }

    /// What a name stands for on this TV with this plan.
    @MainActor func values(of name: StreamName, membership: Membership?) -> StreamValues? {
        switch name {
        case .preset(let p):
            return p.values(displayLines: Self.nativeResolution.height, displayHz: Capabilities.displayHz) { lines, fps in
                Resolution(rawValue: lines).map { !Capabilities.check(StreamMode(resolution: $0, fps: fps), membership: membership).blocked } ?? false
            }
        case .saved(let n): return profiles.saved[n]
        case .custom: return streamName == .custom ? streamValues : profiles.custom
        }
    }

    @MainActor func use(_ name: StreamName, membership: Membership?) {
        guard name != streamName, let v = values(of: name, membership: membership) else { return }
        profiles.use(name, v, now: streamValues)
        mode = StreamMode(resolution: Resolution(rawValue: v.lines) ?? .fhd, fps: v.fps)
        bitrateChoice = v.bitrate
        codec = CodecChoice(rawValue: v.codec) ?? .auto
        finerHud = v.finerHud
        reflex = v.reflex
    }

    func saveProfile(_ name: String) { profiles.save(name, streamValues) }
    func deleteProfile(_ name: String) { profiles.delete(name) }

    /// The way of asking for 4K that last gave a real 4K picture.
    @Published private(set) var route4k: Route?
    /// Ways of asking for 4K that gave a smaller picture on this account.
    @Published private(set) var failedRoutes: Set<Route>
    /// What happened the last few times 4K was asked for.
    @Published private(set) var log4k: [String]

    init() {
        // 1440p until the player asks for more. 4K needs Ultimate and a rig that offers it.
        let resolution = Resolution(rawValue: store.integer(forKey: "resolution")) ?? (Self.nativeResolution.height >= 1440 ? .qhd : Self.nativeResolution)
        let fps = StreamMode.rates.contains(store.integer(forKey: "fps")) ? store.integer(forKey: "fps") : 60
        // 4K at 120 fps used to be offered, and always streamed at 60.
        mode = StreamMode(resolution: resolution, fps: resolution == .uhd ? 60 : fps)
        bitrateChoice = max(0, store.integer(forKey: "bitrate"))
        codec = CodecChoice(rawValue: store.string(forKey: "codec") ?? "") ?? .auto
        region = store.string(forKey: "region") ?? ""
        showStats = store.bool(forKey: "stats")
        statsDetailed = store.bool(forKey: "statsDetailed")
        idleMinutes = (store.object(forKey: "idleMinutes") as? Int).flatMap { IdleClock.choices.contains($0) ? $0 : nil } ?? IdleClock.standard
        saveGameSettings = store.object(forKey: "saveGameSettings") as? Bool ?? true
        vibration = (store.object(forKey: "vibration") as? Int).flatMap { v in Self.vibrations.contains { $0.0 == v } ? v : nil } ?? 100
        deadZone = (store.object(forKey: "deadZone") as? Int).flatMap { Self.deadZones.contains($0) ? $0 : nil } ?? 10
        statsCorner = StatsCorner(rawValue: store.string(forKey: "statsCorner") ?? "") ?? .topRight
        audioLayout = AudioLayout(rawValue: store.string(forKey: "audioLayout") ?? "") ?? .auto
        storeChoice = store.dictionary(forKey: "storeChoice") as? [String: String] ?? [:]
        mouseSensitivity = (store.object(forKey: "mouseSensitivity") as? Double).flatMap { Self.mouseSensitivities.contains($0) ? $0 : nil } ?? 1.0
        portraits = store.dictionary(forKey: "portraits") as? [String: String] ?? [:]
        dynamicBackground = store.object(forKey: "dynamicBackground") as? Bool ?? true
        dlssModel = Self.model(store.string(forKey: "dlssModel"), of: DlssModel.scaling)
        dlssQuality = DlssQuality(rawValue: store.string(forKey: "dlssQuality") ?? "") ?? .game
        dlssScale = (store.object(forKey: "dlssScale") as? Int).flatMap { DlssQuality.scales.contains($0) ? $0 : nil } ?? 65
        // Until 2.0 Ray Reconstruction was on or off, and the recommended frame generation model
        // was one of the numbers of frames.
        dlssRays = Self.model(store.string(forKey: "dlssRaysModel") ?? (store.bool(forKey: "dlssRays") ? "recommended" : nil), of: DlssModel.rays)
        let frames = store.string(forKey: "dlssFrames") ?? ""
        dlssFrames = DlssFrames(rawValue: frames) ?? .game
        dlssFramesModel = Self.model(store.string(forKey: "dlssFramesModel") ?? (["recommended", "x3", "x4"].contains(frames) ? "recommended" : nil), of: DlssModel.framing)
        finerHud = store.bool(forKey: "finerHud")
        reflex = store.object(forKey: "reflex") as? Bool ?? true
        profiles = store.data(forKey: "streamProfiles").flatMap { try? JSONDecoder().decode(StreamProfiles.self, from: $0) } ?? StreamProfiles()
        // From shape 2 the PC client is asked for the way OpenNOW's Android app asks. How the
        // older ways of asking did says nothing about it, so their record is dropped once.
        if store.integer(forKey: "routeShape") < 2 {
            for key in ["route4k", "failedRoutes", "failedRoutesAt"] { store.removeObject(forKey: key) }
            store.set(2, forKey: "routeShape")
        }
        store.removeObject(forKey: "waysUseless") // 2.2.0 kept it, and nothing reads it any more
        route4k = store.string(forKey: "route4k").flatMap(Route.init)
        // A way of asking that failed is tried again after a day. One bad evening on
        // NVIDIA's side should not rule it out for good.
        failedRoutes = Self.recentFailures(store)
        log4k = store.stringArray(forKey: "log4k") ?? []
    }

    private static func model(_ kept: String?, of choices: [DlssModel]) -> DlssModel {
        kept.map(DlssModel.init(rawValue:)).flatMap { choices.contains($0) ? $0 : nil } ?? .game
    }

    /// Failed ways of asking for 4K, less the ones that failed more than a day ago.
    private static func recentFailures(_ store: UserDefaults) -> Set<Route> {
        let failedAt = store.dictionary(forKey: "failedRoutesAt") as? [String: Double] ?? [:]
        let dayAgo = Date().timeIntervalSince1970 - 24 * 3600
        return Set((store.stringArray(forKey: "failedRoutes") ?? []).compactMap(Route.init).filter { (failedAt[$0.rawValue] ?? 0) > dayAgo })
    }

    /// Lets failures older than a day lapse. The app can stay open for days, so this runs
    /// when the Debug page opens and when the local API is asked, not only at launch.
    func expireFailedRoutes() {
        let recent = Self.recentFailures(store)
        if recent != failedRoutes { failedRoutes = recent }
    }

    /// The largest mode that fits what the Apple TV is sending to the TV right now.
    static var nativeResolution: Resolution {
        let lines = Int(min(UIScreen.main.nativeBounds.width, UIScreen.main.nativeBounds.height))
        return Resolution.allCases.first { $0.height <= lines } ?? .fhd
    }

    func markRoute(_ r: Route, worked: Bool) {
        if worked {
            route4k = r
            failedRoutes.remove(r)
        } else {
            if route4k == r { route4k = nil }
            failedRoutes.insert(r)
        }
        var failedAt = store.dictionary(forKey: "failedRoutesAt") as? [String: Double] ?? [:]
        failedAt[r.rawValue] = worked ? nil : Date().timeIntervalSince1970
        store.set(failedAt, forKey: "failedRoutesAt")
        store.set(route4k?.rawValue, forKey: "route4k")
        store.set(failedRoutes.map(\.rawValue), forKey: "failedRoutes")
    }

    func note4k(_ text: String) {
        log4k = Array((log4k + [text]).suffix(6))
        store.set(log4k, forKey: "log4k")
    }

    /// Forget which ways of asking for 4K failed, so they are all tried again.
    func retry4k() {
        failedRoutes = []
        store.set([String](), forKey: "failedRoutes")
        store.removeObject(forKey: "failedRoutesAt")
    }
}

/// Whether a mode can be used here, and a line that says why not or what to expect.
struct Verdict {
    let blocked: Bool
    let note: String?
}

enum Capabilities {
    /// The highest refresh rate this Apple TV can send to the TV. tvOS itself reports 60, but
    /// the A19 box lists 120 Hz modes below 4K that `HDMIMode` can switch to.
    @MainActor static var displayHz: Int { max(60, UIScreen.main.maximumFramesPerSecond, HDMIMode.fastestRate ?? 0) }

    /// The highest rate to ask GeForce NOW for. This is not held to `displayHz`: a 120 fps
    /// stream shown at 60 Hz still puts a newer frame on screen at each refresh, which cuts
    /// a little input lag. If a later tvOS opens 120 Hz output, the same stream fills it.
    static let maxFps = 120

    /// The largest picture the TV takes at 120 Hz, as "1440p", or nil where it can't.
    @MainActor static var fastLines: String? {
        HDMIMode.fastModeSize.flatMap { $0.split(separator: " ").last.map { "\($0)p" } }
    }

    @MainActor static func check(_ mode: StreamMode, membership: Membership?) -> Verdict {
        // The Apple TV puts out 4K at 60 Hz at most, so 4K is only ever asked for at 60 fps
        // (see `NativeRequest.ladder`). Offering 120 there promised something no launch did.
        if mode.fps > 60, mode.height >= 2160 { return Verdict(blocked: true, note: "Up to 1440p") }
        if mode.fps > maxFps { return Verdict(blocked: true, note: "Up to \(maxFps) fps") }
        if let m = membership, m.tier != "Ultimate", !m.modes.isEmpty, !m.modes.contains(where: { $0.height >= mode.height && $0.fps >= mode.fps }) {
            return Verdict(blocked: true, note: "Not in your plan")
        }
        let lines = Settings.nativeResolution.height
        // Above the TV's rate the picture is as smooth as the TV, with a little less lag.
        if mode.fps > displayHz {
            return Verdict(blocked: false, note: lines < mode.height ? "Shown at \(lines)p, \(displayHz) Hz" : "Shown at \(displayHz) Hz")
        }
        if mode.fps > 60, let fast = fastLines {
            return Verdict(blocked: false, note: mode.height > (Int(fast.dropLast()) ?? 0) ? "Shown at \(fast) 120 Hz" : "TV switches to 120 Hz")
        }
        if lines < mode.height {
            return Verdict(blocked: false, note: "Shown at \(lines)p")
        }
        return Verdict(blocked: false, note: nil)
    }
}
