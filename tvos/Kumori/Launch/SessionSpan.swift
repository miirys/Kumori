import Foundation

/// How much of the rig's own limit on one session is left. The rig only says so near the end;
/// until then it is the longest session the plan allows, less what has gone by.
struct SessionSpan: Equatable {
    let seconds: Double
    /// Share of the longest session that is gone, 0 to 1.
    let used: Double

    var low: Bool { seconds < 1800 }
    var label: String { TimeLeft(seconds: seconds, unlimited: false).label }

    /// Hours, as NVIDIA's membership page gives them.
    static func longest(tier: String?) -> Double? {
        switch tier {
        case "Ultimate": return 8
        case "Performance", "Priority", "Founders": return 6
        case "Free": return 1
        default: return nil
        }
    }

    /// `ends` is what the rig said, `since` when the session began. Nil when neither tells.
    static func of(tier: String?, since: Date?, ends: Date?, now: Date = Date()) -> SessionSpan? {
        let most = longest(tier: tier).map { $0 * 3600 }
        let left: Double
        if let ends { left = ends.timeIntervalSince(now) } else if let most, let since { left = most - now.timeIntervalSince(since) } else { return nil }
        let seconds = max(0, left)
        return SessionSpan(seconds: seconds, used: most.map { min(max(1 - seconds / $0, 0), 1) } ?? 0)
    }
}
