import XCTest
@testable import KumoriLaunch

/// What a rig might do when several ports ask it, as the PC app's start_test has it, with a clock of
/// its own.
final class WayChoiceTests: XCTestCase {
    private final class PretendRig: WaysPort {
        enum Manner { case follows, keepsToTheFirst, takesOffence }
        let manner: Manner
        /// Milliseconds there and back by each way.
        let ways: [Double]
        /// Answers that take another time than that, by question.
        var odd: [Int: Double] = [:]
        var lost: Set<Int> = []
        private(set) var now = 0.0
        private(set) var asked: [Int] = []
        private var coming: [(at: Double, answer: WayAnswer)] = []
        private var offended = false
        var isOver: Bool { false }

        init(_ manner: Manner, _ ways: [Double]) { (self.manner, self.ways) = (manner, ways) }

        func ask(_ way: Int, question: Int, openings: Int) {
            asked.append(way)
            if manner == .takesOffence, way != 0 { offended = true }
            guard !offended, !lost.contains(question) else { return }
            let took = odd[question] ?? ways[way]
            coming.append((now + took, WayAnswer(question: question, way: manner == .follows ? way : 0, took: took)))
            coming.sort { $0.at < $1.at }
        }
        func next(until: Double) -> WayAnswer? {
            guard let c = coming.first, c.at <= until else { now = until; return nil }
            now = max(now, c.at)
            return coming.removeFirst().answer
        }
    }
    private let line = [34.0, 38, 26, 33, 40, 28, 34, 36]

    func testItTakesTheShortestWay() {
        let rig = PretendRig(.follows, line)
        let got = WayChoice.run(rig)
        XCTAssertEqual(got.outcome, .moved)
        XCTAssertEqual(got.chosen, 2)
        XCTAssertEqual(rig.asked.last, 2, "the last to have spoken is the one that is used")
        XCTAssertLessThan(rig.now, 300)
        XCTAssertTrue(got.line.contains("went on by number 3"), got.line)
    }

    func testItStaysWhereNoWayIsClearlyBetter() {
        let rig = PretendRig(.follows, [27, 26, 25.5, 30, 33, 27, 28, 40])
        let got = WayChoice.run(rig)
        XCTAssertEqual(got.outcome, .stayed)
        XCTAssertEqual(rig.asked, Array(0..<8) + [0])
        XCTAssertLessThan(rig.now, 150)
    }

    /// One quick answer gets a way a closer look and no more. Nor does one slow one lose the first way
    /// its place.
    func testOneLuckyAnswerDecidesNothing() {
        let rig = PretendRig(.follows, [30, 31, 30, 32, 31, 30, 33, 30])
        rig.odd = [3: 24, 8: 40]
        XCTAssertEqual(WayChoice.run(rig).outcome, .stayed)
    }

    func testARigThatKeepsToTheFirst() {
        let rig = PretendRig(.keepsToTheFirst, line)
        let got = WayChoice.run(rig)
        XCTAssertEqual(got.outcome, .kept)
        XCTAssertEqual(got.chosen, 0)
        XCTAssertEqual(rig.asked.last, 0)
        XCTAssertTrue(got.line.contains("the first one only"), got.line)
    }

    func testARigThatFallsSilent() {
        let rig = PretendRig(.takesOffence, line)
        let got = WayChoice.run(rig)
        XCTAssertEqual(got.outcome, .silent)
        XCTAssertLessThan(rig.now, 700)
    }

    /// With answers lost it still ends on a way that answers, and by the first one if need be.
    func testLostAnswers() {
        let rig = PretendRig(.follows, line)
        rig.lost = [0, 5, 9]
        let got = WayChoice.run(rig)
        XCTAssertEqual(got.outcome, .moved)
        XCTAssertEqual(got.chosen, 2)
        let deaf = PretendRig(.follows, line)
        deaf.lost = [17, 18] // the last word with the better way
        let back = WayChoice.run(deaf)
        XCTAssertEqual(back.outcome, .stayed)
        XCTAssertEqual(back.chosen, 0)
        XCTAssertEqual(deaf.asked.suffix(3), [2, 2, 0])
    }

    func testPicturesThatStayWithTheFirstWay() {
        var watch = WayWatch(now: 100)
        XCTAssertFalse(watch.shouldGoBack(now: 100.1, used: 0, left: 5000), "too soon to tell")
        XCTAssertTrue(watch.shouldGoBack(now: 100.3, used: 200, left: 90_000))
        var good = WayWatch(now: 100)
        XCTAssertFalse(good.shouldGoBack(now: 100.3, used: 90_000, left: 0))
        XCTAssertFalse(good.shouldGoBack(now: 100.6, used: 180_000, left: 1200))
        XCTAssertFalse(good.shouldGoBack(now: 131, used: 180_000, left: 1_000_000), "never in the middle of a game")
    }

    func testNoPictureByTheNewWay() {
        var watch = WayWatch(now: 100)
        XCTAssertFalse(watch.shouldGoBack(now: 101.9, used: 0, left: 0))
        XCTAssertTrue(watch.shouldGoBack(now: 102, used: 0, left: 0))
        var later = WayWatch(now: 100)
        XCTAssertFalse(later.shouldGoBack(now: 104 - 2.5, used: 90_000, left: 0))
        XCTAssertFalse(later.shouldGoBack(now: 103, used: 90_000, left: 0))
        XCTAssertTrue(later.shouldGoBack(now: 103.6, used: 90_000, left: 0), "silent under way")
    }

    func testWhatIsPutDownToIt() {
        func falls(_ o: WaysOutcome?, _ moved: Bool, _ since: Double?, _ ended: Bool = false) -> Bool {
            WaysBlame.falls(on: o, moved: moved, sincePicture: since, endedByRig: ended)
        }
        XCTAssertFalse(falls(nil, false, nil), "nobody was asked")
        XCTAssertTrue(falls(.silent, false, nil))
        XCTAssertTrue(falls(.moved, true, 12))
        XCTAssertTrue(falls(.kept, true, 12), "it had moved, and went back")
        XCTAssertFalse(falls(.stayed, false, 12))
        XCTAssertFalse(falls(.moved, true, 31))
        XCTAssertTrue(falls(.moved, true, 3, true))
        XCTAssertFalse(falls(.moved, true, 8, true), "another device can well have come")
    }

    func testAZoneIsLeftAloneForAWeek() throws {
        let name = "ways-\(UUID().uuidString)"
        let defaults = try XCTUnwrap(UserDefaults(suiteName: name))
        defer { defaults.removePersistentDomain(forName: name) }
        let day = 86_400.0, then = Date(timeIntervalSince1970: 1_800_000_000)
        XCTAssertFalse(WaysMemory.isUseless("a", defaults: defaults, now: then))
        WaysMemory.note("a", defaults: defaults, now: then)
        XCTAssertTrue(WaysMemory.isUseless("a", defaults: defaults, now: then + 6.9 * day))
        XCTAssertFalse(WaysMemory.isUseless("b", defaults: defaults, now: then))
        XCTAssertFalse(WaysMemory.isUseless("a", defaults: defaults, now: then + 7 * day))
        XCTAssertFalse(WaysMemory.isUseless("a", defaults: defaults, now: then - day), "a clock that was wrong")
        WaysMemory.note("b", defaults: defaults, now: then + 8 * day)
        XCTAssertFalse(WaysMemory.isUseless("a", defaults: defaults, now: then + 1))
    }
}
