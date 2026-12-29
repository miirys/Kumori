import Foundation

// Which of several ways to the rig a native stream takes. Providers have paths side by side and pick
// one by a stream's addresses and ports, and the way back from the rig is picked far out there, so
// only the rig itself can tell which is short. Once the channels are open and before PLAY it is
// asked by several sockets, one after the other, and answers whichever spoke last. The PC app does
// the same with the same numbers (pc/src/stream/nvst/Bundle.cpp, `tryWays`), so change both.
//
// This was written against a pretend rig. What a real one does with it was not known then.

/// What came of asking.
enum WaysOutcome: String, Sendable {
    /// Being asked right now.
    case asking
    /// The first way was good enough.
    case stayed
    /// Another way is in use.
    case moved
    /// The rig keeps to the first way, or its pictures do.
    case kept
    /// The rig has not answered since.
    case silent
}

/// An answer to a question, wherever it came.
struct WayAnswer: Equatable, Sendable {
    let question: Int
    /// The socket it came to.
    let way: Int
    /// Milliseconds there and back.
    let took: Double
}

/// The sockets, and a clock in milliseconds.
protocol WaysPort: AnyObject {
    var now: Double { get }
    var isOver: Bool { get }
    /// Opens the way with so many packets and asks for a sign of life. What goes out from then on
    /// goes by this way.
    func ask(_ way: Int, question: Int, openings: Int)
    /// The next answer until then, or nil.
    func next(until: Double) -> WayAnswer?
}

struct WaysResult: Equatable, Sendable {
    let outcome: WaysOutcome
    /// 0 is the first.
    let chosen: Int
    /// For the log: numbers only.
    let line: String
}

enum WayChoice {
    /// The first and seven more. About one in three was a fast one on the line this was made for.
    static let ways = 8
    /// The questions are further apart than most ways differ by, since the rig answers whoever spoke
    /// last. An answer that goes astray is not used.
    static let apart = 8.0
    /// Whoever takes this much longer than the first is no better.
    static let slack = 12.0
    static let patience = 120.0
    /// Less than this is not worth a change.
    static let better = 2.0
    static let rivals = 3, times = 3

    static func run(_ port: WaysPort, ways: Int = WayChoice.ways) -> WaysResult {
        var first = [[Double]](repeating: [], count: ways), again = first, astray = first
        var asked: [(way: Int, decides: Bool)] = []
        var waiting = Set<Int>()

        func ask(_ way: Int, decides: Bool = false, openings: Int = 1) {
            waiting.insert(asked.count)
            asked.append((way, decides))
            port.ask(way, question: asked.count - 1, openings: openings)
        }
        func take(_ answer: WayAnswer) {
            guard waiting.remove(answer.question) != nil else { return }
            let q = asked[answer.question]
            if answer.way != q.way {
                astray[q.way].append(answer.took)
            } else if q.decides {
                again[q.way].append(answer.took)
            } else {
                first[q.way].append(answer.took)
            }
        }
        func listen(until: Double) {
            while !port.isOver, port.now < until, let answer = port.next(until: until) { take(answer) }
        }
        // Until all have answered, or can no longer be better than the first one.
        func hear() {
            let from = port.now
            while !port.isOver, !waiting.isEmpty {
                let until = from + min(patience, first[0].min().map { $0 + slack } ?? patience)
                guard port.now < until, let answer = port.next(until: until) else { return }
                take(answer)
            }
        }

        let began = port.now
        for way in 0..<ways {
            ask(way)
            listen(until: port.now + apart)
        }
        hear()

        func least(_ way: Int) -> Double { first[way].min() ?? .infinity }
        let follow = (1..<ways).filter { !first[$0].isEmpty }
        let closer = follow.filter { least($0) <= least(0) - better || first[0].isEmpty }.sorted { least($0) < least($1) }.prefix(rivals)
        var chosen = 0
        if !closer.isEmpty {
            // The first answer only says who is worth a closer look. What decides is the middle one of
            // three more, for the first way as well, so that no lucky answer does.
            waiting.removeAll()
            for _ in 0..<times {
                for way in [0] + closer {
                    ask(way, decides: true)
                    listen(until: port.now + apart)
                }
            }
            hear()
            // Of two answers the one that speaks against a change counts.
            func middle(_ way: Int) -> Double? {
                let all = again[way].sorted()
                return all.count < 2 ? nil : all[way == 0 ? (all.count - 1) / 2 : all.count / 2]
            }
            if let own = middle(0) {
                var best = own - better
                for way in closer {
                    if let ms = middle(way), ms <= best { (best, chosen) = (ms, way) }
                }
            }
        }
        // It has to be the last to have spoken, and the rig has to have answered it once more.
        var isThere = false
        for wait in [60.0, 80, 120, 200] where !isThere && !port.isOver {
            if wait >= 120 { chosen = 0 }
            let before = first[chosen].count, until = port.now + wait
            ask(chosen, openings: 3)
            while !port.isOver, first[chosen].count == before, port.now < until, let answer = port.next(until: until) { take(answer) }
            isThere = first[chosen].count > before
        }

        let outcome: WaysOutcome = !isThere ? .silent : follow.isEmpty ? .kept : chosen == 0 ? .stayed : .moved
        func list(_ all: [Double]) -> String { all.map { String(format: "%.1f", $0) }.joined(separator: " ") }
        // Put together piece by piece: as one expression each, Apple's compiler gives up on them.
        var told: [String] = []
        for way in 0..<ways {
            var one = "\(way + 1): "
            one += first[way].isEmpty && again[way].isEmpty ? "-" : list(first[way])
            if !again[way].isEmpty { one += " then " + list(again[way]) }
            if !astray[way].isEmpty { one += " (" + list(astray[way]) + " elsewhere)" }
            told.append(one)
        }
        let answers = !follow.isEmpty ? "the rig answered \(follow.count + (first[0].isEmpty ? 0 : 1)) where they asked"
            : astray.contains { !$0.isEmpty } ? "the rig answered the first one only" : "the rig answered none of the others"
        var line = "ways: \(ways) in \(Int(port.now - began)) ms, \(answers) | number and ms there and back: "
        line += told.joined(separator: ", ") + " | "
        line += chosen == 0 ? "stayed with number 1" : "went on by number \(chosen + 1)"
        if !isThere { line += ", but the rig fell silent" }
        return WaysResult(outcome: outcome, chosen: chosen, line: line)
    }
}

/// A rig can answer on the new way and still send the pictures to the first one. Then nothing is won, and
/// a router at home would close that way sooner or later, since nothing goes out by it. The same if
/// nothing comes at all. Only as a stream begins.
struct WayWatch {
    static let look = 0.25, nothing = 2.0, lasts = 30.0
    private let since: Double
    private var lookedAt: Double, heardAt: Double
    private var seen = (used: 0, left: 0)

    /// `now` is in seconds, here and below.
    init(now: Double) { (since, lookedAt, heardAt) = (now, now, now) }

    /// Whether to go back to the first way, by how many bytes of sound and pictures came by the way in
    /// use and by the one that was left, since PLAY.
    mutating func shouldGoBack(now: Double, used: Int, left: Int) -> Bool {
        guard now - lookedAt >= Self.look, now - since <= Self.lasts else { return false }
        let new = (used: used - seen.used, left: left - seen.left)
        if new.used > 0 || new.left > 0 { heardAt = now } else if now - heardAt < Self.nothing { return false }
        (lookedAt, seen) = (now, (used, left))
        return new.left >= new.used
    }
}

/// Where rigs got nothing out of being asked by several ways, or minded it. There a stream goes straight
/// in for a week, and then they are asked again.
enum WaysMemory {
    static let lasts = 7.0 * 86_400
    private static let key = "waysUseless"

    static func isUseless(_ zone: String, in all: [String: Double], now: Double) -> Bool {
        guard let at = all[zone] else { return false }
        return at <= now && now - at < lasts
    }

    static func isUseless(_ zone: String, defaults: UserDefaults = .standard, now: Date = Date()) -> Bool {
        isUseless(zone, in: defaults.dictionary(forKey: key) as? [String: Double] ?? [:], now: now.timeIntervalSince1970)
    }

    static func note(_ zone: String, defaults: UserDefaults = .standard, now: Date = Date()) {
        let at = now.timeIntervalSince1970
        var all = (defaults.dictionary(forKey: key) as? [String: Double] ?? [:]).filter { isUseless($0.key, in: [$0.key: $0.value], now: at) }
        all[zone] = at
        defaults.set(all, forKey: key)
    }
}

/// Whether a stream that broke may have broken because the rig was asked by several ways. Then the rig
/// is gone back to without that, and nothing else is held against it.
enum WaysBlame {
    /// How long after the first picture a stream on another way than the first is put down to it when it
    /// breaks, and when the rig ends it. That could as well be another device.
    static let breaks = 30.0, ends = 5.0

    static func falls(on outcome: WaysOutcome?, moved: Bool, sincePicture: Double?, endedByRig: Bool) -> Bool {
        guard outcome != nil else { return false }
        guard let sincePicture else { return true }
        return moved && sincePicture < (endedByRig ? ends : breaks)
    }
}
