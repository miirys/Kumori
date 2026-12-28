import Foundation

// The stream settings taken together: the modes Kumori comes with, profiles of one's own, and
// "Custom" once something is changed by hand. Foundation only, with tests in KumoriLaunchTests.

/// Everything a mode or a profile sets.
struct StreamValues: Codable, Equatable {
    var lines: Int
    var fps: Int
    /// In Mbps, 0 for Automatic.
    var bitrate: Int
    var codec: String
    var finerHud: Bool
    var reflex: Bool
}

/// The modes Kumori comes with, by the names NVIDIA's app gives them.
enum StreamPreset: String, CaseIterable {
    case balanced, cinematic, competitive, saver

    var label: String { self == .saver ? "Data Saver" : rawValue.capitalized }

    /// What it means here. `allowed` says whether the TV and the plan have a size at a rate.
    func values(displayLines: Int, displayHz: Int, allowed: (_ lines: Int, _ fps: Int) -> Bool) -> StreamValues {
        func lines(_ most: Int) -> Int {
            [2160, 1440, 1080].first { $0 <= most && $0 <= displayLines && allowed($0, 60) } ?? 720
        }
        func make(_ lines: Int, _ fps: Int, _ bitrate: Int, finerHud: Bool = false) -> StreamValues {
            StreamValues(lines: lines, fps: fps > 60 && allowed(lines, 120) ? 120 : 60, bitrate: bitrate, codec: "AUTO",
                         finerHud: finerHud, reflex: true)
        }
        switch self {
        case .balanced: return make(lines(2160), displayHz, 0)
        case .cinematic: return make(lines(2160), 120, 100, finerHud: true)
        case .competitive: return make(lines(1080), 120, 0)
        case .saver: return make(720, 60, 12)
        }
    }
}

/// What the stream is set to as a whole.
enum StreamName: Hashable {
    case preset(StreamPreset)
    case saved(String)
    case custom

    var label: String {
        switch self {
        case .preset(let p): return p.label
        case .saved(let name): return name
        case .custom: return "Custom"
        }
    }

    /// As it is written down. The same as on the PC.
    var key: String {
        switch self {
        case .preset(let p): return p.rawValue
        case .saved(let name): return "saved/" + name
        case .custom: return ""
        }
    }

    init(key: String) {
        if key.hasPrefix("saved/") { self = .saved(String(key.dropFirst(6))) } else { self = StreamPreset(rawValue: key).map(Self.preset) ?? .custom }
    }
}

/// The name in use, the profiles saved, and what was set by hand before a name was picked.
struct StreamProfiles: Codable, Equatable {
    private var key = ""
    private var named: StreamValues?
    private(set) var custom: StreamValues?
    private(set) var saved: [String: StreamValues] = [:]

    static let longestName = 32

    init() {}

    var names: [String] { saved.keys.sorted { $0.localizedCaseInsensitiveCompare($1) == .orderedAscending } }

    /// The name goes as soon as anything it stands for is changed by hand, and is back when that is.
    func name(for now: StreamValues) -> StreamName { named == now ? StreamName(key: key) : .custom }

    /// Every name to choose from.
    func choices(for now: StreamValues) -> [StreamName] {
        StreamPreset.allCases.map(StreamName.preset) + names.map(StreamName.saved)
            + (custom != nil || name(for: now) == .custom ? [.custom] : [])
    }

    /// `values` are set for `name` from here on. What was set by hand is kept to go back to.
    mutating func use(_ name: StreamName, _ values: StreamValues, now: StreamValues) {
        if self.name(for: now) == .custom { custom = now }
        key = name.key
        named = values
    }

    mutating func save(_ text: String, _ now: StreamValues) {
        let name = Self.tidy(text)
        guard !name.isEmpty else { return }
        saved[name] = now
        key = StreamName.saved(name).key
        named = now
    }

    /// What it was set to stays, only without a name.
    mutating func delete(_ name: String) {
        saved[name] = nil
        if key == StreamName.saved(name).key { key = "" }
    }

    func has(_ text: String) -> Bool { saved[Self.tidy(text)] != nil }

    static func tidy(_ text: String) -> String {
        String(text.split(whereSeparator: \.isWhitespace).joined(separator: " ").prefix(longestName))
    }
}
