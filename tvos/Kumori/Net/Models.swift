import Foundation

/// Dates as NVIDIA writes them, with or without fractions of a second. The readers are made
/// once: making one takes far longer than reading a date with it, and a library asked for two
/// a game.
enum ISODate {
    static func parse(_ s: String) -> Date? { whole.date(from: s) ?? fractional.date(from: s) }
    static func string(_ d: Date) -> String { whole.string(from: d) }
    static func fractionalString(_ d: Date) -> String { fractional.string(from: d) }

    // Both are safe from any thread.
    nonisolated(unsafe) private static let whole = ISO8601DateFormatter()
    nonisolated(unsafe) private static let fractional: ISO8601DateFormatter = {
        let f = ISO8601DateFormatter()
        f.formatOptions = [.withInternetDateTime, .withFractionalSeconds]
        return f
    }()
}

struct Variant: Hashable {
    let id: String
    let store: String
    let lastPlayed: Date?
    let selected: Bool
    /// In the user's library on that store.
    let owned: Bool
}

struct Game: Identifiable, Hashable {
    let id: String
    let title: String
    let publisher: String?
    let genres: [String]
    /// Wide artwork for backgrounds.
    let hero: String?
    /// Portrait box art.
    let boxArt: String?
    /// Landscape art for tiles.
    let banner: String?
    /// The game's own logo, on nothing: the image server gives it as a picture with see-through
    /// parts only when it isn't asked for a JPEG.
    let logo: String?
    let variants: [Variant]
    let summary: String?
    /// In-game screenshots, for the game page's lower section. Often empty.
    let screenshots: [String]

    var lastPlayed: Date? { variants.compactMap(\.lastPlayed).max() }

    /// The catalogue sends genres as "ROLE_PLAYING" or "RPG". Shown as "Role Playing" and "RPG".
    static func genreLabel(_ raw: String) -> String {
        let initials: Set<String> = ["RPG", "JRPG", "ARPG", "MMO", "MMORPG", "FPS", "TPS", "RTS", "MOBA", "VR"]
        let words = raw.split(whereSeparator: { $0 == "_" || $0 == " " }).map(String.init)
        return words.enumerated().map { i, word in
            if initials.contains(word.uppercased()) { return word.uppercased() }
            if i > 0, ["to", "and", "of", "the"].contains(word.lowercased()) { return word.lowercased() }
            // A name already in mixed case is kept as it was sent.
            return word == word.uppercased() || word == word.lowercased() ? word.capitalized : word
        }.joined(separator: " ")
    }

    /// A stand-in game, for places that need one to hold before any is chosen. The title
    /// must not be empty: an empty string reads as missing, and the parse would fail.
    static let placeholder = Game(J(["id": "placeholder", "title": "Kumori"]))!

    /// The variant a launch uses: the one picked on the account, else one the player owns,
    /// else the first. (Taking the first outright started a game owned on Epic on Steam.)
    var launchVariant: Variant? { variants.first(where: \.selected) ?? variants.first(where: \.owned) ?? variants.first }

    var store: String? { launchVariant.map { Stores.label($0.store, publisher: publisher) } }

    init?(_ j: J) {
        guard let id = j["id"].string, let title = j["title"].string else { return nil }
        let images = j["images"]
        func image(_ width: Int, _ keys: String..., format: String = "jpg") -> String? {
            for k in keys {
                guard let url = images[k].firstString?.trimmingCharacters(in: .whitespaces), !url.isEmpty else { continue }
                // NVIDIA's image server resizes on request.
                return url.contains("img.nvidiagrid.net") ? "\(url);f=\(format);w=\(width)" : url
            }
            return nil
        }
        self.id = id
        self.title = title
        publisher = j["publisherName"].string ?? j["developerName"].string
        genres = j["genres"].array.compactMap(\.string).map(Self.genreLabel)
        // The marquee is a strip only 620 lines high for most games, which the image server
        // enlarges to whatever is asked for. The hero has the shape of a screen.
        hero = image(3840, "HERO_IMAGE", "MARQUEE_HERO_IMAGE", "SCREENSHOTS", "KEY_ART", "FEATURE_IMAGE")
        boxArt = image(720, "GAME_BOX_ART", "KEY_IMAGE")
        banner = image(1280, "TV_BANNER", "KEY_ART", "HERO_IMAGE", "FEATURE_IMAGE")
        logo = image(640, "GAME_LOGO", format: "webp")
        var seen = Set<String>()
        screenshots = images["SCREENSHOTS"].array.compactMap { s -> String? in
            guard let url = s.string?.trimmingCharacters(in: .whitespaces), !url.isEmpty, seen.insert(url).inserted else { return nil }
            return url.contains("img.nvidiagrid.net") ? "\(url);f=jpg;w=1280" : url
        }.prefix(8).map { $0 }
        variants = j["variants"].array.compactMap { v -> Variant? in
            // Without an id there is nothing to launch.
            guard let variantId = v["id"].string else { return nil }
            let lib = v["gfn"]["library"]
            let played = lib["lastPlayedDate"].string.flatMap(ISODate.parse)
            return Variant(
                id: variantId,
                store: v["appStore"].string ?? "",
                lastPlayed: played,
                selected: lib["selected"].bool == true,
                owned: ["MANUAL", "PLATFORM_SYNC", "IN_LIBRARY"].contains(lib["status"].string ?? "")
            )
        }
        summary = j["shortDescription"].string.map(Self.plain)
    }

    private static let entities: [String: String] = [
        "nbsp": " ", "quot": "\"", "apos": "\u{2019}", "lt": "<", "gt": ">", "amp": "&",
        "lsquo": "\u{2018}", "rsquo": "\u{2019}", "ldquo": "\u{201C}", "rdquo": "\u{201D}",
        "ndash": "\u{2013}", "mdash": "\u{2014}", "hellip": "\u{2026}",
        "trade": "\u{2122}", "reg": "\u{00AE}", "copy": "\u{00A9}",
    ]

    /// Catalogue text as plain words: tags dropped and character codes read. A code it doesn't
    /// know is left as it came.
    static func plain(_ html: String) -> String {
        var rest = Substring(html.replacingOccurrences(of: "<[^>]+>", with: " ", options: .regularExpression))
        var out = ""
        while let at = rest.firstIndex(of: "&") {
            out += rest[..<at]
            rest = rest[at...]
            let body = rest.dropFirst().prefix { $0 != ";" && $0 != "&" && $0 != " " }
            guard body.endIndex < rest.endIndex, rest[body.endIndex] == ";", let text = character(String(body)) else {
                out += "&"
                rest = rest.dropFirst()
                continue
            }
            out += text
            rest = rest[rest.index(after: body.endIndex)...]
        }
        return (out + rest)
            .replacingOccurrences(of: "\\s+", with: " ", options: .regularExpression)
            .trimmingCharacters(in: .whitespaces)
    }

    private static func character(_ code: String) -> String? {
        guard code.hasPrefix("#") else { return entities[code] }
        let digits = code.dropFirst()
        let hex = digits.first == "x" || digits.first == "X"
        guard let n = UInt32(hex ? digits.dropFirst() : digits, radix: hex ? 16 : 10), n >= 32,
              let scalar = Unicode.Scalar(n) else { return nil }
        return n == 39 ? "\u{2019}" : String(Character(scalar))
    }
}

/// A session running in the cloud for this account, possibly started on another device.
struct ActiveSession: Identifiable, Hashable {
    let sessionId: String
    let appId: String
    let status: Int
    let streamingBase: String
    /// The rig or regional host that owns the session. Claims go there first.
    let serverHost: String?
    /// Other hosts that may know the session, for when that one no longer does.
    var hosts: [String] = []

    var id: String { sessionId }

    init?(_ j: J, base: String) {
        guard let id = j["sessionId"].string, let status = j["status"].int, (1...6).contains(status) else { return nil }
        sessionId = id
        self.status = status
        appId = j["sessionRequestData"]["appId"].string ?? ""
        streamingBase = base
        let signal = j["connectionInfo"].array.first { $0["usage"].int == 14 }
        let control = j["sessionControlInfo"]["ip"].firstString
        serverHost = signal?["ip"].firstString ?? control
        if let control, control != serverHost { hosts = [control] }
    }

    init(sessionId: String, appId: String, base: String, host: String?) {
        self.sessionId = sessionId
        self.appId = appId
        status = 2
        streamingBase = base
        serverHost = host
    }
}

/// Store names the way GeForce NOW shows them.
enum Stores {
    private static let names: [String: String] = [
        "STEAM": "Steam", "EPIC": "Epic Games Store", "EPIC_GAMES_STORE": "Epic Games Store", "EGS": "Epic Games Store",
        "UPLAY": "Ubisoft Connect", "UBISOFT": "Ubisoft Connect", "UBISOFT_CONNECT": "Ubisoft Connect",
        "ORIGIN": "EA app", "EA_APP": "EA app", "EA": "EA app",
        "BATTLENET": "Battle.net", "BATTLE_NET": "Battle.net",
        "XBOX": "Xbox", "MICROSOFT": "Xbox", "MICROSOFT_STORE": "Microsoft Store",
        "GOG": "GOG", "HOYOPLAY": "HoYoPlay", "HOYOVERSE": "HoYoPlay", "KURO": "Kuro Games",
        "KURO_GAMES": "Kuro Games", "KUROGAMES": "Kuro Games", "KURO_LAUNCHER": "Kuro Games",
        "KUROGAMESLAUNCHER": "Kuro Games", "KURO_GAMES_LAUNCHER": "Kuro Games",
        "ROCKSTAR": "Rockstar Games Launcher", "WARGAMING": "Wargaming Game Center", "GAIJIN": "Gaijin",
        "BETHESDA": "Bethesda.net", "NEXON": "Nexon", "RIOT": "Riot Client", "RIOT_GAMES": "Riot Client",
        "GAMEPASS": "PC Game Pass", "PC_GAME_PASS": "PC Game Pass", "GFN": "GeForce NOW", "FREE": "Free to play",
    ]

    static func label(_ code: String, publisher: String? = nil) -> String {
        let c = code.trimmingCharacters(in: .whitespaces).uppercased()
        if let n = names[c] { return n }
        if c.isEmpty || ["NONE", "UNKNOWN", "OTHER"].contains(c) {
            if let publisher, !publisher.isEmpty { return "\(publisher) launcher" }
            return "Own launcher"
        }
        return c.replacingOccurrences(of: "_", with: " ").capitalized
    }

    /// The store as one short word, for tight places like the game page's caption: "Epic"
    /// rather than "Epic Games Store", "Kuro" rather than "KuroGamesLauncher".
    static func short(_ code: String, publisher: String? = nil) -> String {
        let full = label(code, publisher: publisher)
        if let s = shortNames[full] { return s }
        // A known one-word name is already short, and keeps its own capitals ("GOG").
        if names.values.contains(full), !full.contains(" ") { return full }
        // Unknown stores: drop the words that only say it's a store, including ones run
        // together ("KUROGAMESLAUNCHER"), and keep the name in front of them.
        var words = full.replacingOccurrences(of: "_", with: " ").split(separator: " ").map(String.init)
        let filler = ["launcher", "games", "game", "store", "client", "center", "centre", "app"]
        words = words.flatMap { w -> [String] in
            var rest = w.lowercased()
            var tail: [String] = []
            var trimmed = true
            while trimmed {
                trimmed = false
                for f in filler where rest.count > f.count && rest.hasSuffix(f) {
                    rest.removeLast(f.count)
                    tail.insert(f, at: 0)
                    trimmed = true
                }
            }
            return [String(w.prefix(rest.count))] + tail
        }
        let kept = words.filter { !filler.contains($0.lowercased()) }
        guard let first = kept.first, !first.isEmpty else { return full }
        // Three letters or fewer are initials.
        let word = first.count > 3 && first == first.uppercased() || first == first.lowercased() ? first.capitalized : first
        return String(word.prefix(14))
    }

    private static let shortNames: [String: String] = [
        "Epic Games Store": "Epic", "Ubisoft Connect": "Ubisoft", "Kuro Games": "Kuro",
        "Rockstar Games Launcher": "Rockstar", "Wargaming Game Center": "Wargaming",
        "Riot Client": "Riot", "Microsoft Store": "Microsoft", "PC Game Pass": "Game Pass",
        "EA app": "EA", "GeForce NOW": "GeForce NOW", "Free to play": "GeForce NOW", "Own launcher": "its own launcher",
    ]
}
