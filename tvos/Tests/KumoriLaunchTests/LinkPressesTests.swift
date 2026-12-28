import XCTest
@testable import KumoriLaunch

final class LinkPressesTests: XCTestCase {
    private typealias Change = LinkPresses.Change

    /// A STATE packet with the part from Kumori Link 2.0 at its end.
    private func packet(number: UInt16, count: UInt8, states: [UInt16]) -> [UInt8] {
        var b = [UInt8](repeating: 0, count: 32)
        b += [UInt8(number & 0xFF), UInt8(number >> 8), count, 0]
        for s in states { b += [UInt8(s & 0xFF), UInt8(s >> 8), 12, 0] }
        return b
    }

    /// Everything the game is given for one slot, until it has caught up.
    private func played(_ p: inout LinkPresses, _ slot: Int = 0) -> [Int] {
        var out = [p.shown(slot: slot)!]
        while p.next(slot: slot) { out.append(p.shown(slot: slot)!) }
        let end = p.shown(slot: slot)!
        if out.last != end { out.append(end) }
        return out
    }

    func testReadsTheExtraPart() {
        XCTAssertEqual(Change(packet: packet(number: 0x1234, count: 2, states: [1, 0x8000])), Change(number: 0x1234, earlier: [1, 0x8000]))
        XCTAssertEqual(Change(packet: packet(number: 7, count: 0, states: [])), Change(number: 7, earlier: []))
        XCTAssertEqual(Change(packet: packet(number: 7, count: 8, states: Array(0..<8)))?.earlier.count, 8)
    }

    func testAnOlderBoxHasNoExtraPart() {
        XCTAssertNil(Change(packet: [UInt8](repeating: 0, count: 32)))
        var p = LinkPresses()
        XCTAssertFalse(p.take(slot: 0, buttons: 1, change: nil))
        XCTAssertFalse(p.take(slot: 0, buttons: 0, change: nil))
        XCTAssertEqual(p.shown(slot: 0), 0)
    }

    func testAPacketCutShortIsNotReadPastItsEnd() {
        let whole = packet(number: 9, count: 3, states: [1, 2, 4])
        XCTAssertNotNil(Change(packet: whole))
        for n in 0..<whole.count { XCTAssertNil(Change(packet: Array(whole.prefix(n))), "\(n) bytes") }
        XCTAssertNil(Change(packet: packet(number: 9, count: 9, states: Array(0..<9))), "There are never more than eight")
        XCTAssertNil(Change(packet: packet(number: 9, count: 255, states: [1])))
    }

    func testAMissedTapIsPlayed() {
        var p = LinkPresses()
        XCTAssertFalse(p.take(slot: 0, buttons: 0, change: Change(number: 5, earlier: [])))
        XCTAssertTrue(p.take(slot: 0, buttons: 0, change: Change(number: 7, earlier: [0x1000, 0])))
        XCTAssertEqual(played(&p), [0x1000, 0])
    }

    func testAMissedReleaseIsPlayedOldestFirst() {
        var p = LinkPresses()
        _ = p.take(slot: 0, buttons: 1, change: Change(number: 5, earlier: [0]))
        XCTAssertTrue(p.take(slot: 0, buttons: 1, change: Change(number: 9, earlier: [0, 2, 0, 1])))
        XCTAssertEqual(played(&p), [0, 2, 0, 1])
    }

    func testTheNumberWrapsAround() {
        var p = LinkPresses()
        _ = p.take(slot: 0, buttons: 0, change: Change(number: 65535, earlier: []))
        XCTAssertFalse(p.take(slot: 0, buttons: 1, change: Change(number: 0, earlier: [0])))
        _ = p.take(slot: 1, buttons: 0, change: Change(number: 65535, earlier: []))
        XCTAssertTrue(p.take(slot: 1, buttons: 0, change: Change(number: 1, earlier: [1, 0])))
        XCTAssertEqual(played(&p, 1), [1, 0])
    }

    func testMissedMoreThanAreListed() {
        var p = LinkPresses()
        _ = p.take(slot: 0, buttons: 0, change: Change(number: 5, earlier: []))
        XCTAssertFalse(p.take(slot: 0, buttons: 4, change: Change(number: 9, earlier: [1, 0])))
        XCTAssertEqual(p.shown(slot: 0), 4)
        XCTAssertFalse(p.take(slot: 0, buttons: 4, change: Change(number: 8, earlier: [1, 0])), "Backwards is no news either")
    }

    func testAForgottenSlotStartsOver() {
        var p = LinkPresses()
        _ = p.take(slot: 0, buttons: 0, change: Change(number: 5, earlier: []))
        p.forget(0)
        XCTAssertFalse(p.take(slot: 0, buttons: 0, change: Change(number: 7, earlier: [1, 0])))
    }

    func testAPressDuringCatchingUpKeepsItsTurn() {
        var p = LinkPresses()
        _ = p.take(slot: 0, buttons: 0, change: Change(number: 1, earlier: []))
        _ = p.take(slot: 0, buttons: 0, change: Change(number: 3, earlier: [1, 0]))
        XCTAssertFalse(p.take(slot: 0, buttons: 2, change: Change(number: 4, earlier: [0, 1, 0])))
        XCTAssertFalse(p.take(slot: 0, buttons: 0, change: Change(number: 5, earlier: [2, 0, 1, 0])))
        XCTAssertEqual(played(&p), [1, 0, 2, 0])
    }

    func testControllersAreApart() {
        var p = LinkPresses()
        _ = p.take(slot: 0, buttons: 0, change: Change(number: 1, earlier: []))
        XCTAssertFalse(p.take(slot: 1, buttons: 8, change: Change(number: 3, earlier: [1, 0])))
        XCTAssertEqual(p.shown(slot: 0), 0)
        XCTAssertEqual(p.shown(slot: 1), 8)
    }
}
