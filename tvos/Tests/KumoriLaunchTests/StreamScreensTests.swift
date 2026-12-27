import XCTest
@testable import KumoriLaunch

/// What the stream's screens say and how they count: the rig's name, the session's limit, the
/// waiting bar and the stats' one sentence.
final class StreamScreensTests: XCTestCase {
    func testRigNames() {
        XCTAssertEqual(RigName.of("4080h / L40S"), "RTX 4080")
        XCTAssertEqual(RigName.of("RTX_5080"), "RTX 5080")
        XCTAssertEqual(RigName.of("L40S"), "RTX 4080")
        XCTAssertEqual(RigName.of("nvidia a10g"), "RTX 3080")
        XCTAssertEqual(RigName.of("RTX T10-16"), "RTX 2080")
        XCTAssertEqual(RigName.of("Some_New  Card"), "Some New Card")
        XCTAssertEqual(RigName.of("id 140805"), "id 140805")
        XCTAssertEqual(RigName.of(""), "")
    }

    func testSessionSpan() {
        let now = Date()
        let hour = 3600.0
        let two = SessionSpan.of(tier: "Ultimate", since: now - 2 * hour, ends: nil, now: now)
        XCTAssertEqual(two?.label, "6 h")
        XCTAssertEqual(two?.used ?? 0, 0.25, accuracy: 0.001)
        XCTAssertEqual(two?.low, false)
        // What the rig says wins over the plan.
        let told = SessionSpan.of(tier: "Ultimate", since: now - 2 * hour, ends: now + 600, now: now)
        XCTAssertEqual(told?.label, "10 min")
        XCTAssertEqual(told?.low, true)
        XCTAssertEqual(SessionSpan.of(tier: "Free", since: now - 9 * hour, ends: nil, now: now), SessionSpan(seconds: 0, used: 1))
        XCTAssertNil(SessionSpan.of(tier: "Ultimate", since: nil, ends: nil, now: now))
        XCTAssertNil(SessionSpan.of(tier: "Something new", since: now, ends: nil, now: now))
        XCTAssertEqual(SessionSpan.of(tier: nil, since: nil, ends: now + 600, now: now)?.used, 0)
    }

    /// The bar never stands still for long, never turns back, and is never full before a picture.
    func testWaitingBar() {
        var p = WaitProgress()
        var last = 0.0
        func run(_ seconds: Double) {
            for _ in 0..<Int(seconds * 60) {
                p.pass(1.0 / 60)
                XCTAssertGreaterThanOrEqual(p.value, last)
                last = p.value
            }
            XCTAssertLessThan(p.value, 1)
        }
        run(1)
        XCTAssertGreaterThan(p.value, 0)
        for place in [7, 4, 6, 1] {
            p.enter(.queued(place))
            XCTAssertNil(p.words)
            run(1)
        }
        // A queue only moves when the service says so, and next in line is as far as it gets.
        XCTAssertEqual(p.value, 0.35, accuracy: 0.001)
        p.enter(.setup(20))
        XCTAssertEqual(p.words, "About 20 seconds")
        run(12)
        XCTAssertEqual(p.words, "About 10 seconds")
        p.enter(.setup(20))
        XCTAssertEqual(p.words, "About 10 seconds")
        run(60)
        XCTAssertEqual(p.words, "A few seconds")
        XCTAssertLessThan(p.value, 0.87)
        p.enter(.connecting)
        XCTAssertNil(p.words)
        run(3)
        XCTAssertGreaterThan(p.value, 0.87)
    }

    func testWaitingBarWithoutAGuess() {
        var p = WaitProgress()
        p.enter(.setup(nil))
        XCTAssertNil(p.words)
        for _ in 0..<600 { p.pass(1.0 / 60) }
        XCTAssertGreaterThan(p.value, 0.3)
    }

    func testTrouble() {
        XCTAssertNil(StreamTrouble(rttMs: 21, lossPct: 0.04, decodeMs: 3, shortfall: nil).words)
        XCTAssertNil(StreamTrouble(rttMs: nil, lossPct: nil, decodeMs: nil, shortfall: nil).words)
        let slow = StreamTrouble(rttMs: 90, lossPct: 0, decodeMs: 3, shortfall: nil)
        XCTAssertEqual(slow.latency, .bad)
        XCTAssertEqual(slow.words, "It takes a while for your presses to reach the game")
        let both = StreamTrouble(rttMs: 90, lossPct: 1, decodeMs: 9, shortfall: nil)
        XCTAssertEqual(both.loss, .felt)
        XCTAssertEqual(both.decode, .felt)
        XCTAssertTrue(both.words?.hasPrefix("Parts of the picture") == true)
        XCTAssertEqual(both.worst, .bad)
        let low = StreamTrouble(rttMs: 90, lossPct: 1, decodeMs: 9, shortfall: "Only 40 of 60 fps")
        XCTAssertEqual(low.words, "Only 40 of 60 fps")
        XCTAssertEqual(low.worst, .felt)
        XCTAssertEqual(StreamTrouble.loss(0.04), "0%")
        XCTAssertEqual(StreamTrouble.loss(1.26), "1.3%")
        XCTAssertNil(StreamTrouble.loss(nil))
    }
}
