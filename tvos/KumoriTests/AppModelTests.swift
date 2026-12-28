import UIKit
import XCTest
@testable import Kumori

/// What Home, Library and Playtime are built from is worked out once, and nothing is
/// announced that didn't change.
@MainActor
final class AppModelTests: XCTestCase {
    private func game(_ id: String, _ title: String, played: String? = nil) -> Game {
        var library: [String: Any] = ["status": "IN_LIBRARY", "selected": true]
        if let played { library["lastPlayedDate"] = played }
        return Game(J(["id": id, "title": title,
                       "variants": [["id": "\(id)-v", "appStore": "STEAM", "gfn": ["library": library]]]]))!
    }

    private func record(_ id: String, seconds: Int) -> StreamRecord {
        StreamRecord(gameId: id, title: nil, startedAt: Date(), endedAt: Date(), seconds: seconds, lowSeconds: 0, endedBy: "left")
    }

    private func session(_ title: String, _ start: String, _ seconds: Int) -> PlayedSession {
        PlayedSession(title: title, start: start, seconds: seconds, startDate: ISODate.parse(start))
    }

    func testFeaturedGame() {
        let a = game("a", "Aster", played: "2026-01-01T00:00:00Z")
        let b = game("b", "Birch", played: "2026-02-01T00:00:00.000Z")
        let c = game("c", "Cedar")
        XCTAssertNil(AppModel.featured([], records: []))
        XCTAssertEqual(AppModel.featured([c], records: [])?.id, "c", "the first game when none was played")
        XCTAssertEqual(AppModel.featured([a, b, c], records: [])?.id, "b", "the last played")
        // Streams count for the game whichever of its stores they were launched from.
        let records = [record("a", seconds: 60), record("c-v", seconds: 100), record("c", seconds: 10)]
        XCTAssertEqual(AppModel.featured([a, b, c], records: records)?.id, "c", "the most streamed here")
        XCTAssertEqual(AppModel.featured([a, b], records: [record("gone", seconds: 900)])?.id, "b")
    }

    func testDerivedListsFollowTheLibrary() {
        let app = AppModel()
        var s = AppModel.FixtureState()
        s.library = [game("b", "Birch", played: "2026-01-01T00:00:00Z"), game("a", "Aster", played: "2026-02-01T00:00:00Z"), game("c", "Cedar")]
        s.shelves = [Shelf(id: "s", title: "New", games: [game("d", "Dogwood\u{2122}"), game("x", "Aster")])]
        app.applyFixture(s)
        XCTAssertEqual(app.libraryAToZ.map(\.id), ["a", "b", "c"])
        XCTAssertEqual(app.recent.map(\.id), ["a", "b"])
        XCTAssertEqual(app.game(titled: "dogwood")?.id, "d")
        XCTAssertEqual(app.game(titled: "ASTER")?.id, "a", "the library's own game first")
        s.library = []
        s.shelves = []
        app.applyFixture(s)
        XCTAssertNil(app.game(titled: "aster"))
        XCTAssertTrue(app.recent.isEmpty)
        XCTAssertNil(app.featuredGame)
    }

    func testPlayHistoryTotals() {
        let kept = Playtime.Kept([
            session("Birch", "2026-03-02T10:00:00Z", 100),
            session("Aster", "2026-03-01T10:00:00Z", 100),
            session("aster\u{2122}", "2026-03-04T10:00:00Z", 0),
            session("Cedar", "2026-03-03T10:00:00Z", 300),
        ])
        XCTAssertEqual(kept.games.map(\.key), ["cedar", "aster", "birch"], "most first, then by title")
        XCTAssertEqual(kept.games.map(\.count), [1, 2, 1])
        XCTAssertEqual(kept.seconds["aster"], 100)
        XCTAssertEqual(kept.last["aster"], ISODate.parse("2026-03-04T10:00:00Z"))
    }

    func testPlayByDay() {
        var cal = Calendar(identifier: .gregorian)
        cal.timeZone = TimeZone(identifier: "UTC")!
        let days = Playtime.byDay([
            session("Birch", "2026-03-02T10:00:00Z", 600),
            session("Aster", "2026-03-04T18:00:00Z", 60),
            session("Cedar", "2026-03-04T12:00:00Z", 300),
            session("aster\u{2122}", "2026-03-04T09:00:00Z", 100),
        ], calendar: cal)
        XCTAssertEqual(days.map(\.seconds), [460, 600])
        XCTAssertEqual(days[0].games.map(\.title), ["Aster", "Cedar"], "what was played last comes first")
        XCTAssertEqual(days[0].games[0].sessions.map(\.seconds), [100, 60], "in the order they were played")
        XCTAssertEqual(Playtime.pages(of: days, rows: 2).map(\.count), [1, 1])
        XCTAssertEqual(Playtime.pages(of: days, rows: 3).map(\.count), [2])
        XCTAssertTrue(Playtime.pages(of: [], rows: 6).isEmpty)
    }

    func testDatesWithAndWithoutFractions() {
        XCTAssertEqual(ISODate.parse("2026-02-01T00:00:00.000Z"), ISODate.parse("2026-02-01T00:00:00Z"))
        XCTAssertNotNil(ISODate.parse("2026-02-01T00:00:00Z"))
        XCTAssertNil(ISODate.parse("yesterday"))
    }
}

final class ImageCacheTests: XCTestCase {
    func testBudgetFollowsTheDevicesMemory() {
        let gb: UInt64 = 1024 * 1024 * 1024
        XCTAssertEqual(TVImageCache.budget(physical: 2 * gb), 256 * 1024 * 1024)
        XCTAssertEqual(TVImageCache.budget(physical: 3 * gb), 384 * 1024 * 1024)
        XCTAssertEqual(TVImageCache.budget(physical: 16 * gb), 480 * 1024 * 1024)
    }

    func testCostIsTheDecodedSize() {
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.preferredRange = .standard
        let image = UIGraphicsImageRenderer(size: CGSize(width: 64, height: 32), format: format).image { _ in }
        XCTAssertGreaterThanOrEqual(TVImageCache.cost(image), 64 * 32 * 4)
    }
}

/// Cards that scrolled away let go of their pictures, the oldest first, and no others do.
@MainActor
final class RestingPicturesTests: XCTestCase {
    private func picture(_ n: Int) -> TVPicture {
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        let url = URL(string: "https://example.invalid/\(n)")!
        let p = TVPicture(url)
        p.show(UIGraphicsImageRenderer(size: CGSize(width: 64, height: 64), format: format).image { _ in }, from: url)
        return p
    }

    func testOldestLetGoFirst() throws {
        let all = (0..<4).map(picture)
        let one = TVImageCache.cost(try XCTUnwrap(all[0].image))
        let resting = TVRestingPictures(limit: one * 2)
        resting.left(all[0])
        resting.left(all[1])
        XCTAssertTrue(all.allSatisfy { $0.image != nil }, "within the limit")
        // The first is back on screen, so it no longer counts.
        resting.back(all[0])
        resting.left(all[2])
        XCTAssertNotNil(all[1].image)
        resting.left(all[3])
        XCTAssertNil(all[1].image, "gone the longest")
        XCTAssertNotNil(all[0].image)
        XCTAssertNotNil(all[2].image)
        XCTAssertNotNil(all[3].image)
    }
}

/// The backgrounds stop only while a game's page really hides them.
final class PageCoversTests: XCTestCase {
    private func settle(_ m: GamePageMotion, from t: inout CFTimeInterval, frames: Int = 600) {
        for _ in 0..<frames {
            t += 1.0 / 60
            _ = m.advance(at: t)
        }
    }

    @MainActor
    func testCoversOnlyWhileOpenAndStill() {
        let m = GamePageMotion()
        var t: CFTimeInterval = 1000
        XCTAssertFalse(m.covers)
        m.open(source: "shelf|a", origin: CGRect(x: 0, y: 0, width: 200, height: 300), sections: [3], reduced: false)
        t += 1.0 / 60
        _ = m.advance(at: t)
        XCTAssertFalse(m.covers, "still growing")
        settle(m, from: &t)
        XCTAssertTrue(m.covers)
        // Scrolling the page doesn't show what is under it.
        m.setScroll(200)
        settle(m, from: &t, frames: 3)
        XCTAssertTrue(m.covers)
        var done = false
        m.close { done = true }
        XCTAssertFalse(m.covers, "moving again before the page starts to shrink")
        settle(m, from: &t)
        XCTAssertTrue(done)
        XCTAssertFalse(m.covers)
    }

    @MainActor
    func testCoversAfterTurningBackAndFading() {
        let m = GamePageMotion()
        var t: CFTimeInterval = 2000
        m.open(source: nil, origin: nil, sections: [3], reduced: true)
        settle(m, from: &t)
        XCTAssertTrue(m.covers)
        m.close {}
        settle(m, from: &t, frames: 2)
        m.reopen()
        XCTAssertFalse(m.covers)
        settle(m, from: &t)
        XCTAssertTrue(m.covers)
        m.fadeOut(reduced: true) {}
        XCTAssertFalse(m.covers)
    }
}
