import Foundation

/// Which of the stream's numbers are bad enough to feel, and the one sentence that says what
/// that means. The limits are the PC app's.
struct StreamTrouble: Equatable {
    enum Level: Int, Comparable {
        case fine, felt, bad
        static func < (a: Level, b: Level) -> Bool { a.rawValue < b.rawValue }
    }

    var rate = Level.fine
    var latency = Level.fine
    var loss = Level.fine
    var decode = Level.fine
    var words: String?

    /// `shortfall` is why the stream is below its frame rate, once it has been for a while.
    init(rttMs: Double?, lossPct: Double?, decodeMs: Double?, shortfall: String?) {
        latency = Self.level(rttMs, 40, 80)
        loss = Self.level(lossPct, 0.5, 2)
        decode = Self.level(decodeMs, 8, 16)
        rate = shortfall == nil ? .fine : .felt
        words = shortfall
            ?? (loss > .fine ? "Parts of the picture are getting lost on the way, so it may break up"
                : latency > .fine ? "It takes a while for your presses to reach the game"
                : decode > .fine ? "This Apple TV is slow to unpack the picture" : nil)
    }

    /// How bad what the sentence is about is.
    var worst: Level { rate > .fine ? rate : max(loss, latency, decode) }

    private static func level(_ v: Double?, _ felt: Double, _ bad: Double) -> Level {
        guard let v else { return .fine }
        return v > bad ? .bad : v > felt ? .felt : .fine
    }

    /// A loss too small to matter reads as none.
    static func loss(_ pct: Double?) -> String? {
        pct.map { $0 < 0.05 ? "0%" : String(format: "%.1f%%", $0) }
    }
}
