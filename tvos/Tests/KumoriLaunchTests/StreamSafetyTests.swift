import XCTest
@testable import KumoriLaunch

final class StreamSafetyTests: XCTestCase {
    func testA50HzTVIsTheReasonEvenWhenEveryFrameIsShown() {
        XCTAssertEqual(FrameHealth.cause(target: 60, shown: 50, decoded: 60, refresh: 50), .display)
        XCTAssertNil(FrameHealth.cause(target: 60, shown: 59.4, decoded: 60, refresh: 59.94))
    }

    func testSlowArrivalIsTheRigOrNetwork() {
        XCTAssertEqual(FrameHealth.cause(target: 60, shown: 51, decoded: 51, refresh: 60), .arriving)
    }

    func testFramesLostOnTheBoxAreDropping() {
        XCTAssertEqual(FrameHealth.cause(target: 60, shown: 45, decoded: 60, refresh: 60), .dropping)
    }

    func test120FpsOnA60HzScreenIsNotLow() {
        // Asked for on purpose: a newer frame at each refresh. Only a shortfall below 60 counts.
        XCTAssertNil(FrameHealth.cause(target: 120, shown: 60, decoded: 120, refresh: 60))
        XCTAssertEqual(FrameHealth.cause(target: 120, shown: 50, decoded: 120, refresh: 50), .display)
    }

    func testOnlyALastingShortfallCounts() {
        var h = FrameHealth()
        XCTAssertNil(h.update(now: 0, target: 60, shown: 40, decoded: 40, refresh: 60))
        XCTAssertNil(h.update(now: 3, target: 60, shown: 40, decoded: 40, refresh: 60))
        XCTAssertEqual(h.update(now: 5.5, target: 60, shown: 40, decoded: 40, refresh: 60), .arriving)
        XCTAssertNil(h.update(now: 6, target: 60, shown: 60, decoded: 60, refresh: 60))
        XCTAssertNil(h.lowSince)
    }

    func testTheSessionLimitIsSaidOnceAtEachMark() {
        XCTAssertNil(SessionEnd.mark(seconds: 0))
        XCTAssertNil(SessionEnd.mark(seconds: 2 * 3600))
        XCTAssertEqual(SessionEnd.mark(seconds: 3600), 60)
        XCTAssertEqual(SessionEnd.mark(seconds: 14 * 60), 15)
        XCTAssertEqual(SessionEnd.mark(seconds: 11 * 60), 15)
        XCTAssertEqual(SessionEnd.mark(seconds: 10 * 60), 10)
        XCTAssertEqual(SessionEnd.mark(seconds: 20), 1)
        XCTAssertEqual(SessionEnd.words(seconds: 20), "Your session ends in 1 minute")
        XCTAssertEqual(SessionEnd.words(seconds: 601), "Your session ends in 11 minutes")
    }

    func testIdleClockWarnsThenEnds() {
        var c = IdleClock(minutes: 30, now: 0)
        XCTAssertFalse(c.warning(at: 60))
        XCTAssertTrue(c.warning(at: 30 * 60 - 100))
        c.touched(at: 30 * 60 - 100)
        XCTAssertFalse(c.warning(at: 30 * 60))
        XCTAssertTrue(c.expired(at: 60 * 60))
        XCTAssertNil(IdleClock(minutes: 0, now: 0).left(at: 1e6))
        XCTAssertFalse(IdleClock(minutes: 0, now: 0).expired(at: 1e6))
    }

    func testTimeLeftCountsDownOnlyWhileStreamingAfterTheReport() {
        let t0 = Date(timeIntervalSince1970: 1_000_000)
        let left = TimeLeft.estimate(reportedHours: 2, unlimited: false, at: t0, liveSince: t0.addingTimeInterval(-600), now: t0.addingTimeInterval(1800))
        XCTAssertEqual(left?.seconds ?? 0, 2 * 3600 - 1800, accuracy: 0.5)
        XCTAssertEqual(left?.label, "1 h 30 min")
        let idle = TimeLeft.estimate(reportedHours: 2, unlimited: false, at: t0, liveSince: nil, now: t0.addingTimeInterval(9999))
        XCTAssertEqual(idle?.label, "2 h")
        XCTAssertEqual(TimeLeft.estimate(reportedHours: nil, unlimited: true, at: nil, liveSince: nil, now: t0)?.label, "Unlimited")
        func label(_ hours: Double) -> String? {
            TimeLeft.estimate(reportedHours: hours, unlimited: false, at: t0, liveSince: nil, now: t0)?.label
        }
        XCTAssertEqual(label(0), "None")
        XCTAssertEqual(label(0.01), "Under a minute")
        XCTAssertEqual(label(0.5), "30 min")
        XCTAssertEqual(label(1.1), "1 h 6 min")
        XCTAssertEqual(label(42.7), "42 h")
    }

    func testLowRateWordsAreOneSentenceWithTheNumbers() {
        let arriving = FrameHealth.words(.arriving, target: 120, shown: 78, decoded: 80.4, refresh: 120)
        XCTAssertTrue(arriving.contains("80 of 120 fps"))
        XCTAssertTrue(FrameHealth.words(.display, target: 60, shown: 50, decoded: 60, refresh: 50).contains("50 Hz"))
        for reason in [BelowTargetReason.display, .arriving, .dropping] {
            let bare = FrameHealth.words(reason, target: 60, shown: nil, decoded: nil, refresh: nil)
            XCTAssertFalse(bare.contains("."), "a notice has no full stops")
        }
    }

    func testTally() {
        var t = StreamTally()
        t.add(fps: 60, rtt: 20, mbps: 40, low: false, interval: 1)
        t.add(fps: 50, rtt: nil, mbps: 30, low: true, interval: 1)
        XCTAssertEqual(t.averageFps, 55)
        XCTAssertEqual(t.fpsMin, 50)
        XCTAssertEqual(t.averageRtt, 20)
        XCTAssertEqual(t.lowSeconds, 1)
    }
}

final class RouteHealthTests: XCTestCase {
    func testABurstIsNotABadWay() {
        var h = RouteHealth()
        h.begin(now: 0)
        XCTAssertFalse(h.update(now: 1, heldUp: 400))
        XCTAssertFalse(h.update(now: 2, heldUp: 400))
    }

    func testSteadyLossIs() {
        var h = RouteHealth()
        h.begin(now: 0)
        for t in 1...5 { XCTAssertFalse(h.update(now: Double(t) * 8, heldUp: t)) }
        XCTAssertTrue(h.update(now: 48, heldUp: 6))
        XCTAssertFalse(h.update(now: 120, heldUp: 6), "A minute later it is forgotten")
    }

    func testAnotherWayOnlyBeforeAnyonePlays() {
        var h = RouteHealth()
        h.begin(now: 100)
        XCTAssertFalse(h.free(now: 102, touched: 0), "Not at once")
        XCTAssertTrue(h.free(now: 110, touched: 0))
        XCTAssertFalse(h.free(now: 110, touched: 107), "Someone plays")
        XCTAssertFalse(h.free(now: 200, touched: 0), "The game has loaded by now")
        h.take(now: 110)
        h.begin(now: 112)
        XCTAssertFalse(h.free(now: 120, touched: 0), "Not again so soon")
        h.begin(now: 500)
        XCTAssertTrue(h.free(now: 510, touched: 0))
        h.take(now: 510)
        h.begin(now: 900)
        XCTAssertFalse(h.free(now: 910, touched: 0), "Twice is enough")
    }

    func testNothingIsSaidForTenMinutes() { XCTAssertEqual(RouteHealth.quietSeconds, 600) }
}
