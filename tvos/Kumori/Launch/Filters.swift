import Foundation

// What can be done to the stream's picture on its way to the screen, and the profiles that keep
// it. The kinds, their ranges, their order and a profile's text are the PC app's
// (pc/src/core/Filters.cpp), so a profile made there works here and the other way round. Change
// one only together with the other.

struct FilterSlider: Equatable {
    let id: String
    let title: String
    let from: Double
    let to: Double
    /// Where it changes nothing.
    var rest = 0.0
    /// Where it is when its filter is added.
    let start: Double
    var unit = "%"
    /// It picks a colour on the wheel.
    var hue = false

    func fit(_ v: Double) -> Double { v.isFinite ? min(max(v.rounded(), from), to) : rest }

    /// How far one press goes: the whole way in forty.
    var stride: Double { max(1, ((to - from) / 40).rounded()) }

    /// "+20%", with a sign where it goes both ways.
    func said(_ v: Double) -> String {
        "\(v < 0 ? "\u{2212}" : from < 0 && v > 0 ? "+" : "")\(Int(abs(v)))\(unit)"
    }
}

struct FilterKind: Equatable {
    /// What stands for it in a profile's text, so it is never given to another.
    let number: UInt8
    let id: String
    let title: String
    /// A new one goes at the end, for the same reason.
    let sliders: [FilterSlider]

    static func of(_ id: String) -> FilterKind? { all.first { $0.id == id } }

    static let all: [FilterKind] = {
        func s(_ id: String, _ title: String, _ from: Double, _ to: Double, _ rest: Double, _ start: Double) -> FilterSlider {
            FilterSlider(id: id, title: title, from: from, to: to, rest: rest, start: start)
        }
        return [
            FilterKind(number: 1, id: "sharpen", title: "Sharpen", sliders: [
                s("amount", "Intensity", 0, 100, 0, 50), s("grain", "Ignore Film Grain", 0, 100, 0, 17)]),
            FilterKind(number: 2, id: "sharpenPlus", title: "Sharpen+", sliders: [
                s("amount", "Intensity", 0, 100, 0, 50), s("texture", "Texture Details", 0, 100, 0, 25)]),
            FilterKind(number: 3, id: "details", title: "Details", sliders: [
                s("sharpen", "Sharpen", 0, 100, 0, 20), s("clarity", "Clarity", -100, 100, 0, 35),
                s("toning", "HDR Toning", -100, 100, 0, 20), s("bloom", "Bloom", 0, 100, 0, 0)]),
            FilterKind(number: 4, id: "color", title: "Color", sliders: [
                FilterSlider(id: "tint", title: "Tint Color", from: 0, to: 360, start: 30, unit: "\u{B0}", hue: true),
                s("tintAmount", "Tint Intensity", 0, 100, 0, 0), s("temperature", "Temperature", -100, 100, 0, 0),
                s("vibrance", "Vibrance", -100, 100, 0, 25)]),
            FilterKind(number: 5, id: "brightness", title: "Brightness / Contrast", sliders: [
                s("exposure", "Exposure", -100, 100, 0, 0), s("contrast", "Contrast", -100, 100, 0, 0),
                s("highlights", "Highlights", -100, 100, 0, 0), s("shadows", "Shadows", -100, 100, 0, 0),
                s("gamma", "Gamma", -100, 100, 0, 0)]),
            FilterKind(number: 6, id: "night", title: "Night Mode", sliders: [s("amount", "Intensity", 0, 100, 0, 50)]),
            FilterKind(number: 7, id: "mono", title: "Black & White", sliders: [s("amount", "Intensity", 0, 100, 0, 100)]),
            FilterKind(number: 8, id: "colorblind", title: "Colorblind", sliders: [
                s("protan", "Protanopia", 0, 100, 0, 0), s("deutan", "Deuteranopia", 0, 100, 0, 100),
                s("tritan", "Tritanopia", 0, 100, 0, 0)]),
            FilterKind(number: 9, id: "vignette", title: "Vignette", sliders: [
                s("amount", "Intensity", 0, 100, 0, 40), s("size", "Size", 0, 100, 50, 50)]),
            FilterKind(number: 10, id: "tilt", title: "Tilt-Shift", sliders: [
                s("blur", "Blur", 0, 100, 0, 60), s("area", "Sharp Area", 0, 100, 30, 30),
                s("place", "Position", -100, 100, 0, 0)]),
            FilterKind(number: 11, id: "film", title: "Old Film", sliders: [
                s("sepia", "Sepia", 0, 100, 0, 70), s("grain", "Grain", 0, 100, 0, 40)]),
            FilterKind(number: 12, id: "letterbox", title: "Letterbox", sliders: [s("size", "Size", 0, 100, 0, 50)]),
        ]
    }()
}

/// One filter in a profile, with a value for each of its sliders.
struct PictureFilter: Equatable, Identifiable {
    let id: String
    var on = true
    var values: [String: Double]

    var kind: FilterKind { FilterKind.of(id)! }

    func value(_ slider: FilterSlider) -> Double { values[slider.id] ?? slider.rest }

    static func fresh(_ k: FilterKind) -> PictureFilter {
        PictureFilter(id: k.id, values: Dictionary(uniqueKeysWithValues: k.sliders.map { ($0.id, $0.start) }))
    }
}

struct FilterProfile: Equatable {
    var name: String
    var filters: [PictureFilter] = []
}

/// The profiles, and which one is in use. One always stays.
struct FilterBook: Equatable {
    static let mostProfiles = 24
    static let longestName = 32
    static let longestCode = 2000

    private(set) var profiles: [FilterProfile]
    private(set) var at = 0
    /// All of it, on or off.
    var on = true

    var profile: FilterProfile { profiles[at] }
    var stack: [PictureFilter] { profile.filters }
    var full: Bool { profiles.count >= Self.mostProfiles }
    /// The kinds the profile in use hasn't got yet.
    var missing: [FilterKind] { FilterKind.all.filter { k in !stack.contains { $0.id == k.id } } }

    init() {
        profiles = []
        for _ in 0..<3 { profiles.append(FilterProfile(name: unique(""))) }
    }

    // MARK: Filters

    func filter(_ id: String) -> PictureFilter? { stack.first { $0.id == id } }

    private mutating func edit(_ id: String, _ change: (inout PictureFilter) -> Void) {
        guard let i = stack.firstIndex(where: { $0.id == id }) else { return }
        change(&profiles[at].filters[i])
    }

    mutating func add(_ id: String) {
        guard let k = FilterKind.of(id), filter(id) == nil else { return }
        profiles[at].filters.append(.fresh(k))
    }

    mutating func remove(_ id: String) { profiles[at].filters.removeAll { $0.id == id } }
    mutating func setOn(_ id: String, _ on: Bool) { edit(id) { $0.on = on } }
    /// Back to where it was when added.
    mutating func reset(_ id: String) { edit(id) { $0.values = PictureFilter.fresh($0.kind).values } }

    mutating func set(_ id: String, _ slider: String, _ value: Double) {
        guard value.isFinite, let s = FilterKind.of(id)?.sliders.first(where: { $0.id == slider }) else { return }
        edit(id) { $0.values[slider] = s.fit(value) }
    }

    // MARK: Profiles

    mutating func pick(_ i: Int) { if profiles.indices.contains(i) { at = i } }

    /// A new empty one, in use at once.
    @discardableResult mutating func create(_ name: String = "") -> Bool {
        guard !full else { return false }
        profiles.append(FilterProfile(name: unique(name)))
        at = profiles.count - 1
        return true
    }

    mutating func rename(_ i: Int, _ name: String) {
        guard profiles.indices.contains(i), !Self.cleaned(name).isEmpty else { return }
        profiles[i].name = unique(name, except: i)
    }

    mutating func erase(_ i: Int) {
        guard profiles.indices.contains(i), profiles.count > 1 else { return }
        profiles.remove(at: i)
        if at > i { at -= 1 }
        at = min(at, profiles.count - 1)
    }

    /// A name from somewhere else: one line, no marks that turn writing around, not too long.
    /// Counted in UTF-16, as the PC app counts.
    static func cleaned(_ name: String) -> String {
        var out: [UInt16] = []
        for c in name.utf16.prefix(longestCode) {
            if isSpace(c) {
                if let last = out.last, last != 0x20 { out.append(0x20) }
            } else if !isControl(c), c != 0xFFFD, !isFormat(c) || c == 0x200D { out.append(c) }
        }
        if out.last == 0x20 { out.removeLast() }
        return text(out.prefix(longestName))
    }

    /// Half a letter at the end is dropped, and spaces with it.
    private static func text(_ units: ArraySlice<UInt16>) -> String {
        var units = units
        if let last = units.last, (0xD800..<0xDC00).contains(last) { units.removeLast() }
        while units.last == 0x20 { units.removeLast() }
        return String(decoding: units, as: UTF16.self)
    }

    /// The name as it can be used: cleaned, and with a number when another has it already.
    private func unique(_ name: String, except: Int? = nil) -> String {
        func taken(_ n: String) -> Bool {
            profiles.indices.contains { $0 != except && profiles[$0].name.lowercased() == n.lowercased() }
        }
        let clean = Self.cleaned(name)
        if !clean.isEmpty, !taken(clean) { return clean }
        var n = clean.isEmpty ? 1 : 2
        while true {
            let end = " \(n)"
            var start = Array((clean.isEmpty ? "Profile" : clean).utf16.prefix(Self.longestName - end.utf16.count))
            if let last = start.last, (0xD800..<0xDC00).contains(last) { start.removeLast() }
            let whole = String(decoding: start, as: UTF16.self) + end
            if !taken(whole) { return whole }
            n += 1
        }
    }

    private static func category(_ c: UInt16) -> Unicode.GeneralCategory? { Unicode.Scalar(c)?.properties.generalCategory }
    private static func isFormat(_ c: UInt16) -> Bool { category(c) == .format }
    private static func isControl(_ c: UInt16) -> Bool { category(c) == .control }
    private static func isSpace(_ c: UInt16) -> Bool {
        if (0x09...0x0D).contains(c) || c == 0x20 || c == 0x85 || c == 0xA0 { return true }
        switch category(c) {
        case .spaceSeparator, .lineSeparator, .paragraphSeparator: return true
        default: return false
        }
    }

    // MARK: A profile as text
    // After the mark: how long the name is, the name, then for each filter its number, whether it
    // is on together with how many sliders it has, and their values in two bytes each. Four bytes
    // of a checksum end it. A later Kumori may know more filters and more sliders, and both can
    // be skipped. Letters and digits only, none of them easily taken for another.

    private static let mark = "KUMORI1-"
    private static let letters = Array("0123456789ABCDEFGHJKMNPQRSTVWXYZ".utf8)
    private static let quotes = Set("\"'`<>\u{201C}\u{201D}\u{201E}\u{2018}\u{2019}\u{AB}\u{BB}".utf16)

    var code: String {
        let name = Array(profile.name.utf8)
        var out = [UInt8(truncatingIfNeeded: name.count)] + name
        for f in stack {
            let k = f.kind
            out += [k.number, UInt8(k.sliders.count) | (f.on ? 0x80 : 0)]
            for s in k.sliders {
                let v = UInt16(bitPattern: Int16(clamping: Int(f.value(s))))
                out += [UInt8(v >> 8), UInt8(v & 255)]
            }
        }
        return Self.mark + Self.spelled(out + SHA256Sum.of(out).prefix(4))
    }

    /// Adds the profile the text stands for and puts it in use. Its name, or nil when the text
    /// isn't one or there is no room.
    mutating func add(code text: String) -> String? {
        guard !full, let (name, filters) = Self.read(text) else { return nil }
        profiles.append(FilterProfile(name: unique(name), filters: filters))
        at = profiles.count - 1
        return profile.name
    }

    private static func read(_ text: String) -> (name: String, filters: [PictureFilter])? {
        guard text.utf16.count <= longestCode else { return nil }
        // Chat apps break lines and put quotes around things.
        let line = text.utf16.filter { !isSpace($0) && !isFormat($0) && !quotes.contains($0) }
        guard line.count >= mark.utf16.count,
              String(decoding: line.prefix(mark.utf16.count), as: UTF16.self).uppercased() == mark,
              let all = unspelled(line.dropFirst(mark.utf16.count)), all.count > 4 else { return nil }
        let bytes = Array(all.dropLast(4))
        guard Array(all.suffix(4)) == Array(SHA256Sum.of(bytes).prefix(4)) else { return nil }
        var at = 1 + Int(bytes[0])
        guard at <= bytes.count else { return nil }
        let name = String(decoding: bytes[1..<at], as: UTF8.self)
        var filters: [PictureFilter] = []
        while at < bytes.count {
            guard at + 2 <= bytes.count else { return nil }
            let kind = FilterKind.all.first { $0.number == bytes[at] }
            let on = bytes[at + 1] & 0x80 != 0, count = Int(bytes[at + 1] & 0x7F)
            at += 2
            guard at + count * 2 <= bytes.count else { return nil }
            if let kind, !filters.contains(where: { $0.id == kind.id }) {
                var f = PictureFilter(id: kind.id, on: on, values: [:])
                for (i, s) in kind.sliders.enumerated() {
                    let here = at + i * 2
                    f.values[s.id] = i < count ? s.fit(Double(Int16(bitPattern: UInt16(bytes[here]) << 8 | UInt16(bytes[here + 1])))) : s.rest
                }
                filters.append(f)
            }
            at += count * 2
        }
        return (name, filters)
    }

    private static func spelled(_ bytes: [UInt8]) -> String {
        var out: [UInt8] = []
        var held = 0, bits = 0
        for b in bytes {
            held = (held << 8 | Int(b)) & 0xFFFF
            bits += 8
            while bits >= 5 {
                bits -= 5
                out.append(letters[held >> bits & 31])
            }
        }
        if bits > 0 { out.append(letters[held << (5 - bits) & 31]) }
        return String(decoding: out, as: UTF8.self)
    }

    /// Nil when a letter is not one of ours.
    private static func unspelled(_ text: ArraySlice<UInt16>) -> [UInt8]? {
        var out: [UInt8] = []
        var held = 0, bits = 0
        for c in text {
            guard c < 128 else { return nil }
            let upper = (0x61...0x7A).contains(c) ? UInt8(c - 0x20) : UInt8(c)
            guard let at = letters.firstIndex(of: upper) else { return nil }
            held = (held << 5 | at) & 0xFFFF
            bits += 5
            if bits >= 8 {
                bits -= 8
                out.append(UInt8(held >> bits & 255))
            }
        }
        return out
    }

    // MARK: Keeping it

    /// As the PC app writes it down.
    var json: Data {
        let list = profiles.map { p in
            ["name": p.name, "filters": p.filters.map { ["id": $0.id, "on": $0.on, "values": $0.values] as [String: Any] }] as [String: Any]
        }
        return (try? JSONSerialization.data(withJSONObject: ["on": on, "profile": at, "profiles": list] as [String: Any], options: [.sortedKeys])) ?? Data()
    }

    /// What was kept, as far as it makes sense. Without any, three empty profiles.
    init(json: Data?) {
        self.init()
        guard let json, let kept = try? JSONSerialization.jsonObject(with: json) as? [String: Any], !kept.isEmpty else { return }
        on = kept["on"] as? Bool ?? true
        profiles = []
        for p in (kept["profiles"] as? [Any] ?? []).prefix(Self.mostProfiles) {
            let p = p as? [String: Any] ?? [:]
            var made = FilterProfile(name: unique(p["name"] as? String ?? ""))
            for case let f as [String: Any] in p["filters"] as? [Any] ?? [] {
                guard let k = (f["id"] as? String).flatMap(FilterKind.of), !made.filters.contains(where: { $0.id == k.id }) else { continue }
                let values = f["values"] as? [String: Any] ?? [:]
                made.filters.append(PictureFilter(id: k.id, on: f["on"] as? Bool ?? true, values: Dictionary(uniqueKeysWithValues: k.sliders.map {
                    ($0.id, $0.fit((values[$0.id] as? NSNumber)?.doubleValue ?? $0.rest))
                })))
            }
            profiles.append(made)
        }
        if profiles.isEmpty { profiles = [FilterProfile(name: unique(""))] }
        at = min(max(kept["profile"] as? Int ?? 0, 0), profiles.count - 1)
    }
}

/// SHA-256 (FIPS 180-4), for the few bytes that end a profile's text. Written out because this
/// code is also tested where there is no CryptoKit.
enum SHA256Sum {
    private static let k: [UInt32] = [
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
    ]

    static func of(_ message: [UInt8]) -> [UInt8] {
        var h: [UInt32] = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19]
        var data = message + [0x80]
        while data.count % 64 != 56 { data.append(0) }
        let length = UInt64(message.count) * 8
        for i in (0..<8).reversed() { data.append(UInt8(truncatingIfNeeded: length >> (UInt64(i) * 8))) }
        func turn(_ x: UInt32, _ n: UInt32) -> UInt32 { x >> n | x << (32 - n) }
        var w = [UInt32](repeating: 0, count: 64)
        for block in stride(from: 0, to: data.count, by: 64) {
            for i in 0..<16 {
                let j = block + i * 4
                w[i] = UInt32(data[j]) << 24 | UInt32(data[j + 1]) << 16 | UInt32(data[j + 2]) << 8 | UInt32(data[j + 3])
            }
            for i in 16..<64 {
                let a = w[i - 15], b = w[i - 2]
                let s0 = turn(a, 7) ^ turn(a, 18) ^ a >> 3
                let s1 = turn(b, 17) ^ turn(b, 19) ^ b >> 10
                w[i] = w[i - 16] &+ s0 &+ w[i - 7] &+ s1
            }
            var v = h
            for i in 0..<64 {
                let e = v[4], a = v[0]
                let s1 = turn(e, 6) ^ turn(e, 11) ^ turn(e, 25)
                let pick = (e & v[5]) ^ (~e & v[6])
                let t1 = v[7] &+ s1 &+ pick &+ k[i] &+ w[i]
                let s0 = turn(a, 2) ^ turn(a, 13) ^ turn(a, 22)
                let most = (a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2])
                v = [t1 &+ s0 &+ most, v[0], v[1], v[2], v[3] &+ t1, v[4], v[5], v[6]]
            }
            for i in 0..<8 { h[i] = h[i] &+ v[i] }
        }
        return h.flatMap { [UInt8($0 >> 24), UInt8($0 >> 16 & 255), UInt8($0 >> 8 & 255), UInt8($0 & 255)] }
    }
}
