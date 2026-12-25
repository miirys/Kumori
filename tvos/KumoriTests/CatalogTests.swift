import XCTest
@testable import Kumori

/// Reading GeForce NOW's catalog.
final class CatalogTests: XCTestCase {
    private func variant(_ id: String?, _ store: String, status: String = "NOT_OWNED", selected: Bool = false) -> [String: Any] {
        var v: [String: Any] = ["appStore": store, "gfn": ["library": ["status": status, "selected": selected]]]
        if let id { v["id"] = id }
        return v
    }

    private func game(_ variants: [[String: Any]]) -> Game { Game(J(["id": "g", "title": "Game", "variants": variants]))! }

    func testTheStoreAGameStartsOn() {
        let steam = variant("s", "STEAM"), epic = variant("e", "EPIC", status: "IN_LIBRARY")
        XCTAssertEqual(game([steam, epic]).launchVariant?.id, "e", "the one that is owned")
        XCTAssertEqual(game([variant("s", "STEAM", selected: true), epic]).launchVariant?.id, "s", "the one picked on the account")
        XCTAssertEqual(game([steam, variant("x", "XBOX")]).launchVariant?.id, "s", "else the first")
        XCTAssertEqual(game([variant(nil, "STEAM"), variant("x", "XBOX")]).variants.map(\.id), ["x"])
    }

    /// A game with its own launcher has a store of NONE or UNKNOWN. It must stay playable.
    func testGamesWithTheirOwnLauncherAreKept() {
        XCTAssertEqual(game([variant("n", "NONE"), variant("u", "UNKNOWN")]).variants.map(\.id), ["n", "u"])
    }

    func testBothDateShapesAreRead() {
        for text in ["2026-05-01T10:00:00Z", "2026-05-01T10:00:00.000Z"] {
            let g = Game(J(["id": "g", "title": "Game", "variants": [["id": "v", "gfn": ["library": ["lastPlayedDate": text]]]]]))
            XCTAssertEqual(g?.lastPlayed, Date(timeIntervalSince1970: 1_777_629_600), text)
        }
    }

    func testDescriptionsArePlainWords() {
        XCTAssertEqual(Game.plain("<b>Tom &amp; Kit&#39;s</b> &ldquo;big&rdquo; day&hellip;"), "Tom & Kit\u{2019}s \u{201C}big\u{201D} day\u{2026}")
        XCTAssertEqual(Game.plain("Caf&#xE9;&nbsp;Racer&trade;"), "Caf\u{e9} Racer\u{2122}")
        XCTAssertEqual(Game.plain("R&D &amp;quot; &unknown; &"), "R&D &quot; &unknown; &", "read once, and only what it knows")
    }

    func testARepeatedScreenshotIsShownOnce() {
        let g = Game(J(["id": "g", "title": "Game", "images": ["SCREENSHOTS": ["https://a.example/1", "https://a.example/2", "https://a.example/1"]]]))
        XCTAssertEqual(g?.screenshots, ["https://a.example/1", "https://a.example/2"])
    }

    func testShortStoreNames() {
        let names = ["GOG", "EA_APP", "EPIC", "STEAM", "GFN", "KUROGAMESLAUNCHER", "PLAYCO"].map { Stores.short($0) }
        XCTAssertEqual(names, ["GOG", "EA", "Epic", "Steam", "GeForce NOW", "Kuro", "Playco"])
    }

    private func page(_ ids: [String], next: String?) -> String {
        let items = ids.map { #"{"id":"\#($0)","title":"\#($0)"}"# }.joined(separator: ",")
        return #"{"data":{"apps":{"items":[\#(items)],"pageInfo":{"hasNextPage":\#(next != nil),"endCursor":"\#(next ?? "")"}}}}"#
    }

    func testALibraryIsReadToItsEndWithoutRepeats() async throws {
        // By the page asked for, not by turn: a request still running from another test would take one.
        let pages = ["": page(["a", "b"], next: "1"), "1": page(["b", "c"], next: "2"), "2": page(["d"], next: nil)]
        StubProtocol.install { r in Self.cursor(r).flatMap { pages[$0] }.map { (200, $0) } }
        let games = try await Nvidia.library(token: "t", vpcId: "v")
        XCTAssertEqual(games.map(\.id), ["a", "b", "c", "d"])
    }

    /// The page a catalog request asks for, or nil for any other request.
    private static func cursor(_ r: URLRequest) -> String? {
        guard let stream = r.httpBodyStream else { return nil }
        stream.open()
        defer { stream.close() }
        var body = Data()
        var part = [UInt8](repeating: 0, count: 4096)
        while case let n = stream.read(&part, maxLength: part.count), n > 0 { body.append(contentsOf: part[..<n]) }
        let j = try? JSONSerialization.jsonObject(with: body) as? [String: Any]
        return (j?["variables"] as? [String: Any])?["cursor"] as? String
    }

    func testAFailedLookupIsNotAnEmptyLibrary() async {
        StubProtocol.install { _ in (200, #"{"data":{"apps":null},"errors":[{"message":"down"}]}"#) }
        do {
            _ = try await Nvidia.library(token: "t", vpcId: "v")
            XCTFail("read as an empty library")
        } catch {}
    }

    func testAServerThatStumblesOnceIsAskedAgain() async throws {
        let turn = Counter()
        StubProtocol.install { [page = page(["a"], next: nil)] r in
            guard Self.cursor(r) != nil else { return nil }
            return turn.next() == 0 ? (502, "") : (200, page)
        }
        let games = try await Nvidia.library(token: "t", vpcId: "v")
        XCTAssertEqual(games.map(\.id), ["a"])
    }

    private final class Counter: @unchecked Sendable {
        private let lock = NSLock()
        private var n = 0
        func next() -> Int { lock.withLock { defer { n += 1 }; return n } }
    }
}

/// Reading the play history, whose shape NVIDIA doesn't document.
final class PlaytimeTests: XCTestCase {
    private func one(_ d: [String: Any]) -> PlayedSession? { Playtime.parse(["sessions": [d]]).first }

    func testAStartAndAnEndSayHowLongItWas() {
        let s = one(["gameTitle": "Game", "startTime": "2026-05-01T10:00:00Z", "endTime": "2026-05-01T11:30:00Z", "totalPlaytime": 7])
        XCTAssertEqual(s?.seconds, 5400)
    }

    func testAVendorIsNotAnEnd() {
        let s = one(["title": "Game", "startTime": "2026-05-01T10:00:00Z", "vendorDate": "2026-05-09T10:00:00Z", "durationMinutes": 20])
        XCTAssertEqual(s?.seconds, 1200)
    }

    func testTheUnitComesFromTheName() {
        XCTAssertEqual(one(["title": "G", "playtimeInSeconds": 90])?.seconds, 90)
        XCTAssertEqual(one(["title": "G", "playtime": 90])?.seconds, 5400)
        XCTAssertEqual(one(["title": "G", "durationMs": 90_000])?.seconds, 90)
        XCTAssertEqual(one(["title": "G", "hoursPlayed": 1.5])?.seconds, 5400)
        XCTAssertEqual(one(["title": "G", "duration": "PT1H2M3S"])?.seconds, 3723)
    }

    func testNumbersNoSessionCanHaveAreLeftOut() {
        XCTAssertNil(one(["title": "G", "duration": "nan"]))
        XCTAssertNil(one(["title": "G", "duration": "inf"]))
        XCTAssertNil(one(["title": "G", "duration": 1e300]))
    }

    /// The store wins over the platform, whichever way the dictionary happens to be ordered.
    func testTheStoreIsReadBeforeThePlatform() {
        XCTAssertEqual(one(["title": "G", "duration": 60, "platform": "PC", "appStore": "STEAM"])?.store, "STEAM")
    }
}

/// What Settings offers and what a launch then asks for.
@MainActor
final class SettingsTests: XCTestCase {
    func test120FpsIsNotOfferedAt4K() {
        XCTAssertTrue(Capabilities.check(StreamMode(resolution: .uhd, fps: 120), membership: nil).blocked)
        XCTAssertFalse(Capabilities.check(StreamMode(resolution: .uhd, fps: 60), membership: nil).blocked)
        XCTAssertFalse(Capabilities.check(StreamMode(resolution: .qhd, fps: 120), membership: nil).blocked)
    }

    func testAutomaticBitrateIsNotAPickedOne() {
        let saved = UserDefaults.standard.object(forKey: "bitrate")
        defer { UserDefaults.standard.set(saved, forKey: "bitrate") }
        let s = Settings()
        s.bitrateChoice = 50
        XCTAssertTrue(Settings().bitrateChosen)
        s.bitrateChoice = 0
        XCTAssertFalse(Settings().bitrateChosen)
        XCTAssertEqual(Settings().bitrateMbps, 50)
    }
}

/// Which screen B on a Kumori Link controller goes back from.
@MainActor
final class LinkBackTests: XCTestCase {
    func testThePageOnTopGoesBackFirst() {
        let back = LinkBack()
        var ran: [String] = []
        func screen(_ name: String, _ frame: CGRect) -> LinkBack.Entry {
            let e = LinkBack.Entry()
            e.frame = frame
            e.action = { ran.append(name) }
            back.add(e)
            return e
        }
        let pane = screen("pane", CGRect(x: 580, y: 200, width: 1260, height: 820))
        let page = screen("page", CGRect(x: 0, y: 0, width: 1920, height: 1080))
        let button = CGRect(x: 700, y: 800, width: 200, height: 80)
        back.action(around: button)?()
        back.remove(page)
        back.action(around: button)?()
        XCTAssertNil(back.action(around: CGRect(x: 100, y: 300, width: 200, height: 80)), "the categories have no Back of their own")
        withExtendedLifetime(pane) { XCTAssertEqual(ran, ["page", "pane"]) }
    }
}
