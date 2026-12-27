import Foundation

/// How far along the way to a picture is, for the bar on the waiting screen. The service only
/// guesses how long a rig takes, so the bar keeps to that for most of the way and then goes
/// slower and slower, but never stands still and never turns back.
struct WaitProgress: Equatable {
    enum Step: Equatable {
        case asking
        case queued(Int)
        /// The rig is being set up, with the service's guess in seconds where it has one.
        case setup(Double?)
        case connecting
    }

    private(set) var value = 0.0
    private var step = Step.asking
    /// Where in the queue it began.
    private var joined = 0
    /// Seconds in this step.
    private var since = 0.0
    /// Where the bar was when the rig began to be set up, and how much of that time has gone.
    private var from = 0.0
    private var setUp = 0.0

    static let usualSetup = 20.0

    mutating func enter(_ next: Step) {
        guard next != step else { return }
        switch (step, next) {
        case (.queued, .queued): break
        case (.setup, .setup): break
        case (_, .setup): from = value; setUp = 0; since = 0
        default: since = 0
        }
        step = next
        if case .queued(let place) = next {
            joined = max(joined, place)
            value = max(value, 0.03 + 0.32 * Double(joined - place + 1) / Double(max(1, joined)))
        }
    }

    /// `dt` seconds have gone by. A queue only moves when the service says so.
    mutating func pass(_ dt: Double) {
        let dt = min(max(dt, 0), 0.1)
        since += dt
        switch step {
        case .queued: return
        case .asking: value = max(value, 0.03 * (1 - exp(-since / 0.3)))
        case .setup(let guess):
            setUp += dt / Self.length(guess)
            value = max(value, from + (0.86 - from) * Self.along(setUp))
        case .connecting: value = max(value, 0.88 + 0.08 * (1 - exp(-since / 0.9)))
        }
    }

    /// "About 15 seconds", to the next five, while a rig with a known time is set up.
    var words: String? {
        guard case .setup(let guess?) = step, guess > 0 else { return nil }
        let s = Int(((1 - setUp) * guess / 5).rounded(.up)) * 5
        return s > 5 ? "About \(s) seconds" : "A few seconds"
    }

    private static func length(_ guess: Double?) -> Double { guess.flatMap { $0 > 0 ? $0 : nil } ?? usualSetup }
    static func along(_ x: Double) -> Double { x < 0.8 ? x : 0.8 + 0.18 * (1 - exp(-(x - 0.8) / 0.18)) }
}
