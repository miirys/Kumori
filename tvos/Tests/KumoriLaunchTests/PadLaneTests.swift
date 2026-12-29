import XCTest
@testable import KumoriLaunch

final class PadLaneTests: XCTestCase {
    /// The sticks never wait for a lost report, and a press is never overtaken by what follows it.
    func testOnlyPressesAndWhatFollowsThemKeepTheirTurn() {
        var lane = PadLane()
        func keeps(_ slot: Int = 0, _ buttons: Int = 0, rt: Int = 0, at ms: UInt64) -> Bool {
            lane.keepsTurn(slot: slot, buttons: buttons, lt: 0, rt: rt, now: ms * 1000)
        }
        XCTAssertFalse(keeps(at: 1))
        XCTAssertTrue(keeps(0, 0x1000, at: 2))
        XCTAssertFalse(keeps(1, at: 3), "each pad for itself")
        XCTAssertTrue(keeps(at: 60), "the release")
        XCTAssertTrue(keeps(at: 120), "must not get there before the tap")
        XCTAssertFalse(keeps(at: 220))
        XCTAssertFalse(keeps(rt: 20, at: 221))
        XCTAssertTrue(keeps(rt: 255, at: 222))
        XCTAssertFalse(keeps(rt: 200, at: 400), "held")
    }
}
