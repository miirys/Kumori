import Foundation

// The judgements behind the stats warning, the idle timer and the time left, kept apart
// from the UI so they can be tested without a stream. Foundation only.

/// Why a stream is below what it was set up for. Each case points at a different place to
/// fix it, so the overlay says which.
public enum BelowTargetReason: String, Codable, Equatable {
    /// The TV's refresh rate is lower than the stream's frame rate (a 50 Hz mode, say).
    case display
    /// Frames arrive from the rig slower than asked: the network or the rig.
    case arriving
    /// Frames arrive in time, but this Apple TV doesn't get them all onto the screen.
    case dropping
}

/// Watches the frame rate on screen against the stream's target, and only calls it low once
/// it has stayed low for a few seconds, so a single hitch doesn't light the warning.
public struct FrameHealth: Equatable {
    /// How long a shortfall has to last before it counts.
    public static let hold: Double = 5
    /// Below this share of the expected rate counts as low. 60 fps target, 54 or less.
    public static let share: Double = 0.9
    /// How long a game has been played before a low frame rate is mentioned.
    public static let quietSeconds: Double = 600

    public private(set) var lowSince: Double?
    public private(set) var reason: BelowTargetReason?

    public init() {}

    /// The rate a stream at `target` fps can show on a display refreshing at `refresh` Hz.
    public static func expected(target: Int, refresh: Double?) -> Double {
        guard let refresh, refresh > 1 else { return Double(target) }
        return min(Double(target), refresh)
    }

    /// Feeds one measurement. `now` is seconds on any steady clock. Returns the reason the
    /// stream is low, or nil while it is fine (or hasn't been low for long enough yet).
    @discardableResult
    public mutating func update(now: Double, target: Int, shown: Double?, decoded: Double?, refresh: Double?) -> BelowTargetReason? {
        guard target > 0 else { reset(); return nil }
        let cause = Self.cause(target: target, shown: shown, decoded: decoded, refresh: refresh)
        guard let cause else { reset(); return nil }
        if lowSince == nil { lowSince = now }
        guard now - (lowSince ?? now) >= Self.hold else { return nil }
        reason = cause
        return cause
    }

    public mutating func reset() {
        lowSince = nil
        reason = nil
    }

    /// What is wrong right now, ignoring how long it has lasted.
    public static func cause(target: Int, shown: Double?, decoded: Double?, refresh: Double?) -> BelowTargetReason? {
        // A display below 60 Hz (or below a slower stream's own rate) caps what can be seen,
        // whatever arrives. A 120 fps stream on a 60 Hz TV is a choice, not a fault: it cuts
        // a little lag, so that alone isn't called low.
        if let refresh, refresh > 1, refresh < Double(min(target, 60)) - 1.5 { return .display }
        let want = expected(target: target, refresh: refresh) * share
        guard let rate = shown ?? decoded, rate < want else { return nil }
        if let decoded, decoded < Double(target) * share { return .arriving }
        return shown == nil ? .arriving : .dropping
    }

    /// One sentence that stands on its own, on the stats card and in the notice, with the
    /// numbers in it and where to look.
    public static func words(_ reason: BelowTargetReason, target: Int, shown: Double?, decoded: Double?, refresh: Double?) -> String {
        switch reason {
        case .display:
            guard let refresh else { return "Your TV\u{2019}s refresh rate is too low for \(target) fps" }
            return "Your TV is set to \(hz(refresh)), so the stream can\u{2019}t reach \(target) fps"
        case .arriving:
            let what = decoded.map { "Only \(String(format: "%.0f", $0)) of \(target) fps is arriving" } ?? "Not every frame is arriving"
            return "\(what), so your connection or the rig may be slow"
        case .dropping:
            let what = shown.map { "shows \(String(format: "%.0f", $0)) of \(target) fps" } ?? "can\u{2019}t show every frame"
            return "This Apple TV \(what), so try a lower resolution or frame rate"
        }
    }

    /// "50 Hz", "59.94 Hz".
    public static func hz(_ v: Double) -> String {
        abs(v - v.rounded()) < 0.05 ? "\(Int(v.rounded())) Hz" : String(format: "%.2f Hz", v)
    }
}

/// Watches for a way through the network that keeps losing packets. Each loss holds a picture for
/// a round trip, and the rig stays with the way it was given until the stream is made again.
public struct RouteHealth: Equatable {
    /// Seconds with a picture held up, out of the last `span`, that make a way a bad one.
    static let enough = 6, span: Double = 60
    /// Nobody plays yet when nothing is touched this long into a stream, and how long that lasts.
    static let resting: Double = 5, settling: Double = 60
    static let between: Double = 300, most = 2
    /// The same time without a word as for a low frame rate.
    public static let quietSeconds = FrameHealth.quietSeconds

    private var began: Double = 0
    private var seen = 0
    private var times: [Double] = []
    private var taken = 0
    private var takenAt: Double = 0

    public init() {}

    /// A new stream, which is a new way. What was done about the ones before still counts.
    public mutating func begin(now: Double) {
        began = now
        seen = 0
        times = []
    }

    /// `heldUp` is the stream's running total of packets that had to be asked for again. True
    /// while the way is a bad one: one burst is one second of these, however much it holds up.
    public mutating func update(now: Double, heldUp: Int) -> Bool {
        if heldUp > seen { times.append(now) }
        seen = heldUp
        times.removeAll { now - $0 > Self.span }
        return times.count >= Self.enough
    }

    /// Whether another way can be taken now without getting in anyone's way: before anyone
    /// plays, while the game loads.
    public func free(now: Double, touched: Double) -> Bool {
        if taken >= Self.most || (taken > 0 && now - takenAt < Self.between) { return false }
        return touched < began + Self.resting && now - began >= Self.resting && now - began <= Self.settling
    }

    public mutating func take(now: Double) {
        taken += 1
        takenAt = now
    }
}

/// The rig's own limit on one session. It may repeat how long is left as often as it likes,
/// so it is said once at each mark, and not at all while there is still over an hour to go.
public enum SessionEnd {
    /// In minutes.
    static let marks = [60, 30, 15, 10, 5, 2, 1]

    /// The mark `seconds` has reached, or nil when it says nothing worth a notice.
    public static func mark(seconds: Int) -> Int? {
        guard seconds > 0 else { return nil }
        return marks.last { minutes(seconds) <= $0 }
    }

    public static func words(seconds: Int) -> String {
        let m = minutes(seconds)
        return "Your session ends in \(m) \(m == 1 ? "minute" : "minutes")"
    }

    private static func minutes(_ seconds: Int) -> Int { (seconds + 59) / 60 }
}

/// The idle timer: how long since anyone touched a controller, and when that ends the session.
public struct IdleClock: Equatable {
    /// The choices offered in Settings, in minutes. 0 is off.
    public static let choices = [0, 15, 30, 60]
    public static let standard = 30
    /// The warning comes up this long before the end.
    public static let warning: Double = 120

    public let limit: Double
    public private(set) var lastInput: Double

    /// `minutes` 0 turns it off.
    public init(minutes: Int, now: Double) {
        limit = Double(max(0, minutes)) * 60
        lastInput = now
    }

    public var on: Bool { limit > 0 }

    public mutating func touched(at now: Double) { lastInput = max(lastInput, now) }

    /// Seconds until the session is ended, never below zero. Nil when the timer is off.
    public func left(at now: Double) -> Double? {
        guard on else { return nil }
        return max(0, limit - (now - lastInput))
    }

    public func warning(at now: Double) -> Bool {
        guard let left = left(at: now) else { return false }
        return left <= Self.warning && left > 0
    }

    public func expired(at now: Double) -> Bool { left(at: now) == 0 }

    /// "Off", "15 minutes", "1 hour".
    public static func label(_ minutes: Int) -> String {
        switch minutes {
        case ...0: return "Off"
        case 60: return "1 hour"
        default: return "\(minutes) minutes"
        }
    }
}

/// The membership's play time left, counted down while a stream plays. NVIDIA reports it
/// when asked; between asks, time spent streaming is taken off.
public struct TimeLeft: Equatable {
    public let seconds: Double
    public let unlimited: Bool

    /// `reported` is what NVIDIA said, `at` when. `liveSince` is when the current stream's
    /// picture came up, if one is playing: only time after both counts against it.
    public static func estimate(reportedHours: Double?, unlimited: Bool, at reportedAt: Date?, liveSince: Date?, now: Date) -> TimeLeft? {
        if unlimited { return TimeLeft(seconds: .infinity, unlimited: true) }
        guard let hours = reportedHours else { return nil }
        var used = 0.0
        if let live = liveSince {
            let from = max(live, reportedAt ?? live)
            used = max(0, now.timeIntervalSince(from))
        }
        return TimeLeft(seconds: max(0, hours * 3600 - used), unlimited: false)
    }

    /// "86 h", "2 h 40 min", "35 min", "Under a minute", "None" or "Unlimited". Ten hours and
    /// up drop the minutes, and so does a whole number of hours, rather than "2 h 0 min".
    public var label: String {
        if unlimited { return "Unlimited" }
        let s = Int(seconds.rounded())
        if s <= 0 { return "None" }
        if s < 60 { return "Under a minute" }
        let m = s / 60
        if m < 60 { return "\(m) min" }
        if m >= 600 { return "\(m / 60) h" }
        return m % 60 == 0 ? "\(m / 60) h" : "\(m / 60) h \(m % 60) min"
    }
}

/// Running totals over one stream, for the past streams list.
public struct StreamTally: Equatable {
    public private(set) var samples = 0
    public private(set) var fpsSum = 0.0
    public private(set) var fpsMin: Double?
    public private(set) var rttSum = 0.0
    public private(set) var rttCount = 0
    public private(set) var mbpsSum = 0.0
    public private(set) var mbpsCount = 0
    public private(set) var lowSeconds = 0.0

    public init() {}

    /// One stats sample. `interval` is the seconds since the last one.
    public mutating func add(fps: Double?, rtt: Double?, mbps: Double?, low: Bool, interval: Double) {
        if let fps {
            samples += 1
            fpsSum += fps
            fpsMin = min(fpsMin ?? fps, fps)
        }
        if let rtt { rttSum += rtt; rttCount += 1 }
        if let mbps { mbpsSum += mbps; mbpsCount += 1 }
        if low { lowSeconds += max(0, min(interval, 5)) }
    }

    public var averageFps: Double? { samples > 0 ? fpsSum / Double(samples) : nil }
    public var averageRtt: Double? { rttCount > 0 ? rttSum / Double(rttCount) : nil }
    public var averageMbps: Double? { mbpsCount > 0 ? mbpsSum / Double(mbpsCount) : nil }
}
