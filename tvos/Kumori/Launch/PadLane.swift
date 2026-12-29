import Foundation

/// Which of a controller's reports have to arrive in the order they were sent, on the native route.
///
/// Where one is lost, the sticks must not wait until it was sent again: the next report says all of it
/// anew, and the rig leaves out what comes late by its number. A press and its release do keep their
/// turn, and so does what follows them closely. Were the press the one that is late, a stick's report
/// from after the release would get there first, and there would be nothing left of a quick tap. The PC
/// app does the same (pc/src/pads/PadSender.cpp, `laneFor`).
struct PadLane {
    /// What games take for a trigger that is pressed.
    static let pulled = 30
    /// Until a lost report has arrived after all, in microseconds.
    static let sentAgain: UInt64 = 150_000

    private struct Held {
        var pressed = 0
        var until: UInt64 = 0
    }
    private var held: [Int: Held] = [:]

    mutating func keepsTurn(slot: Int, buttons: Int, lt: Int, rt: Int, now: UInt64) -> Bool {
        var one = held[slot] ?? Held()
        let pressed = (buttons & 0xffff) | (lt > Self.pulled ? 1 << 16 : 0) | (rt > Self.pulled ? 1 << 17 : 0)
        if pressed != one.pressed { one = Held(pressed: pressed, until: now + Self.sentAgain) }
        held[slot] = one
        return now < one.until
    }
}
