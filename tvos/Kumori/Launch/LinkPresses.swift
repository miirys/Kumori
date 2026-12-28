import Foundation

// Button presses that got lost between the Kumori Link box and here. Each packet says how often
// the buttons have changed and what they were just before (docs/kumori-link-protocol.md).
// Foundation only, with tests in KumoriLaunchTests.

struct LinkPresses {
    /// How long each missed state is given to the game: more than a frame.
    static let hold = 0.02

    struct Change: Equatable {
        /// Of this controller's last button change. Wraps around.
        let number: UInt16
        /// The buttons before this state, newest first.
        let earlier: [UInt16]

        /// Reads it from a whole STATE packet. Nil when the box is older than 2.0 and doesn't send
        /// it, or when the packet is shorter than it says.
        init?(packet b: [UInt8]) {
            guard b.count >= Self.start + 4 else { return nil }
            let count = Int(b[Self.start + 2])
            guard count <= 8, b.count >= Self.start + 4 + 4 * count else { return nil }
            func u16(_ i: Int) -> UInt16 { UInt16(b[i]) | UInt16(b[i + 1]) << 8 }
            number = u16(Self.start)
            earlier = (0..<count).map { u16(Self.start + 4 + 4 * $0) }
        }

        init(number: UInt16, earlier: [UInt16]) {
            self.number = number
            self.earlier = earlier
        }

        /// The four bytes every packet begins with, then the 28 an older box sends.
        private static let start = 32
    }

    private var last: [Int: UInt16] = [:]
    private var waiting: [Int: [Int]] = [:]
    private var newest: [Int: Int] = [:]
    /// More than this is not worth catching up with.
    private static let most = 9

    /// Takes in a packet's buttons. True when states have been missed, which `shown` then gives
    /// one after the other.
    mutating func take(slot: Int, buttons: Int, change: Change?) -> Bool {
        let was = newest[slot]
        newest[slot] = buttons
        var missed: [Int] = []
        if let change {
            if let before = last[slot] {
                let steps = Int(change.number &- before)
                if steps > 1, steps <= change.earlier.count + 1 {
                    missed = change.earlier.prefix(steps - 1).reversed().map(Int.init)
                }
            }
            last[slot] = change.number
        }
        var line = waiting[slot] ?? []
        // Still catching up: what was the newest until now gets its turn as well.
        if !line.isEmpty, let was, was != buttons { line.append(was) }
        line += missed
        waiting[slot] = line.isEmpty ? nil : Array(line.suffix(Self.most))
        return !missed.isEmpty
    }

    /// The buttons to give to the game now.
    func shown(slot: Int) -> Int? { waiting[slot]?.first ?? newest[slot] }

    /// The state shown has had its time. False once there is nothing left to catch up with.
    mutating func next(slot: Int) -> Bool {
        guard var line = waiting[slot] else { return false }
        line.removeFirst()
        waiting[slot] = line.isEmpty ? nil : line
        return !line.isEmpty
    }

    mutating func forget(_ slot: Int) {
        last[slot] = nil
        waiting[slot] = nil
        newest[slot] = nil
    }

    /// Lets go of the buttons and of what was still to come, but still knows the number.
    mutating func release(_ slot: Int) {
        waiting[slot] = nil
        newest[slot] = 0
    }

    mutating func reset() { self = LinkPresses() }
}
