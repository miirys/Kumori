import Foundation

/// What retransmission requests achieved, in the terms of the seat's `0x20a` stats report.
public struct NvstNackCounters: Equatable, Sendable {
    /// Requests sent; one request can name many packets.
    public var requestsSent: UInt64 = 0
    /// Packets named across all requests, retries included.
    public var packetsRequested: UInt64 = 0
    /// Requested packets that then arrived in time to fill their gap.
    public var packetsReceived: UInt64 = 0
    /// Packets named again because the first answer did not arrive.
    public var packetsRetried: UInt64 = 0
}

/// Which missing video packets to ask the seat for, when to ask again, and how long an answer is
/// still worth waiting for. Owned by `NvstVideoReceiver` and used under its lock.
///
/// The official client runs the same loop in `NackTracker::GetNackBatch`: a first request once
/// its initial delay has passed, another each time the round trip plus a back-off has gone by
/// without the packet (a few are asked for a second time much sooner here), and no more after `video.rtpNackMaxRetries` — the 3 this client announces.
/// The two delays are configuration bytes whose values were not recovered, so the ones here are
/// this client's own.
struct NvstNackTracker {
    /// Requests per packet before it is given up.
    static let maximumRequests = 3
    /// Added to the round trip before a request counts as unanswered: the seat's own handling
    /// time and ordinary arrival jitter.
    static let retryMarginNanoseconds: UInt64 = 5_000_000
    /// The longest any packet is waited for, whatever the round trip. Frames behind the gap are
    /// held for this long, so it bounds the freeze a slow or silent seat can cause.
    static let maximumWaitNanoseconds: UInt64 = 80_000_000
    /// More missing packets than this is an outage, which a keyframe repairs sooner.
    static let maximumPending = 128
    /// Used until the first measured round trip; the official tracker starts at 30 ms as well.
    static let defaultRoundTripNanoseconds: UInt64 = 30_000_000
    /// How long a gap may stay open before the first request goes out. The official tracker also
    /// waits an initial delay before its first request. This one had none: every packet that merely
    /// arrived out of order was asked for again at once. On the f473521 4K run that showed as
    /// resend requests followed by the originals turning up late ("stale"), 1,955 resends against
    /// 362 losses. Each needless request makes the seat resend and count loss it never had, and
    /// those rate knocks lined up with the stutter maddie saw every time the resend counter rose.
    /// A few milliseconds lets reordering settle; a real loss still asks well inside one frame.
    static let reorderGraceNanoseconds: UInt64 = 4_000_000
    /// The grace once the last repair packet behind the gap has gone by. Only the order can still
    /// be to blame then, and a network that swaps no packets needs no longer.
    static let shortGraceNanoseconds: UInt64 = 1_000_000
    /// A few missing packets are asked for twice in short order. Whatever lost them may well take
    /// what is sent again, and waiting to find that out costs another round trip.
    static let quickRetryNanoseconds: UInt64 = 10_000_000
    static let fewPending = 24

    private struct Entry {
        let detectedAt: UInt64
        var lastRequestAt: UInt64 = 0
        var requests = 0
    }

    var roundTripNanoseconds = NvstNackTracker.defaultRoundTripNanoseconds
    private(set) var counters = NvstNackCounters()
    private var pending: [UInt64: Entry] = [:]
    /// The newest packet nothing sent with it can still repair.
    private var passedIndex: UInt64 = 0
    /// How late a packet has been that was only out of order, halved now and then.
    private var swapNanoseconds: UInt64 = 0
    private var swapHalvedAt: UInt64 = 0

    var isEmpty: Bool { pending.isEmpty }

    private var retryInterval: UInt64 { roundTripNanoseconds + Self.retryMarginNanoseconds }

    /// The fixed ceiling, stretched to cover one answer to the first request: with the reorder
    /// grace in front of it, any round trip above ~70 ms used to give the gap up before the
    /// resent packet could possibly arrive, so every request was wasted and every loss became
    /// a keyframe. Still bounded, so a silent seat cannot hold frames for long.
    static let longestWaitNanoseconds: UInt64 = 200_000_000
    private var maximumWait: UInt64 {
        min(Self.longestWaitNanoseconds,
            max(Self.maximumWaitNanoseconds, Self.reorderGraceNanoseconds + Self.quickRetryNanoseconds + 2 * retryInterval))
    }

    private var shortGrace: UInt64 {
        min(max(swapNanoseconds * 3 / 2, Self.shortGraceNanoseconds), Self.reorderGraceNanoseconds)
    }

    /// The last repair packet of the block that ends at `index` has come.
    mutating func notePassed(_ index: UInt64) { passedIndex = max(passedIndex, index) }

    /// Registers packets that were skipped over by a later arrival.
    mutating func noteMissing(_ indices: ClosedRange<UInt64>, now: UInt64) {
        guard indices.count <= Self.maximumPending - pending.count else { return }
        for index in indices { pending[index] = Entry(detectedAt: now) }
    }

    /// A missing packet turned up. `wasResent` is false for one rebuilt locally from FEC, which
    /// the seat never sent again.
    mutating func noteArrived(_ index: UInt64, wasResent: Bool, now: UInt64) {
        guard let entry = pending.removeValue(forKey: index), wasResent else { return }
        if entry.requests > 0 { counters.packetsReceived += 1 }
        if now >= swapHalvedAt + 15_000_000_000 {
            swapNanoseconds /= 2
            swapHalvedAt = now
        }
        // Here before an answer can be: it was on its way all along.
        let after = now >= entry.detectedAt ? now - entry.detectedAt : 0
        if after < roundTripNanoseconds / 2 { swapNanoseconds = max(swapNanoseconds, after) }
    }

    /// Stops waiting for everything up to and including `index`: the gap was given up.
    mutating func abandon(through index: UInt64) {
        pending = pending.filter { $0.key > index }
    }

    func isPending(_ index: UInt64) -> Bool { pending[index] != nil }

    /// A packet nobody needs any more.
    mutating func forget(_ index: UInt64) { pending[index] = nil }

    /// Whether there will be something to ask for without another packet coming first.
    func willAsk(now: UInt64) -> Bool {
        pending.contains { $0.value.requests < Self.maximumRequests && now < $0.value.detectedAt + maximumWait }
    }

    /// The packets to ask for now, in order, marking them as asked.
    mutating func takeDue(now: UInt64) -> [UInt64] {
        let few = pending.count <= Self.fewPending
        let short = shortGrace
        var due: [UInt64] = []
        for (index, entry) in pending {
            switch entry.requests {
            case 0:
                guard now >= entry.detectedAt + (index <= passedIndex ? short : Self.reorderGraceNanoseconds) else { continue }
            case 1 where few:
                guard now >= entry.lastRequestAt + Self.quickRetryNanoseconds else { continue }
            default:
                guard entry.requests < Self.maximumRequests, now >= entry.lastRequestAt + retryInterval else { continue }
            }
            due.append(index)
        }
        guard !due.isEmpty else { return [] }
        // One request holds no more than this. The rest go out with the next.
        due = Array(due.sorted().prefix(NvstRtpNackRequest.maximumPackets))
        for index in due {
            if pending[index]!.requests > 0 { counters.packetsRetried += 1 }
            pending[index]!.lastRequestAt = now
            pending[index]!.requests += 1
        }
        counters.requestsSent += 1
        counters.packetsRequested += UInt64(due.count)
        return due
    }

    /// Whether an answer for `index` can still arrive: it has requests left, or its last one is
    /// not overdue yet.
    func isAwaiting(_ index: UInt64, now: UInt64) -> Bool {
        guard let entry = pending[index], now < entry.detectedAt + maximumWait else { return false }
        return entry.requests < Self.maximumRequests || now < entry.lastRequestAt + retryInterval
    }
}
