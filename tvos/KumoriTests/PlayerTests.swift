import XCTest
@testable import Kumori

/// Starting, leaving and picking up a game, against a session service that answers from memory.
@MainActor
final class PlayerTests: XCTestCase {
    private var settings: Settings!
    private var app: AppModel!
    private var player: Player!
    private let game = Game(J(["id": "100", "title": "One", "variants": [["id": "100", "appStore": "STEAM"]]]))!

    override func setUp() async throws {
        settings = Settings()
        app = AppModel()
        var s = AppModel.FixtureState()
        s.tokens = Tokens(access: "a", refresh: nil, id: nil, expiresAt: Date().addingTimeInterval(3600), client: "c", user: "user-1")
        s.library = [game]
        app.applyFixture(s)
        player = Player(app: app, settings: settings)
    }

    override func tearDown() async throws {
        if player.active { player.leave() }
        StubProtocol.install { _ in nil }
    }

    private func wait(_ seconds: Double = 8, until done: () -> Bool) async throws {
        let end = Date().addingTimeInterval(seconds)
        while !done(), Date() < end { try await Task.sleep(for: .milliseconds(20)) }
        XCTAssertTrue(done(), "still waiting after \(seconds) s, phase \(String(describing: player.phase))")
    }

    private var stopped: Bool {
        if case .ended(_, error: true) = player.phase { return true }
        return false
    }

    /// Play used to say nothing until the last stream's teardown was over.
    func testPlayShowsTheWaitingScreenAtOnce() {
        StubProtocol.install { _ in nil }
        player.play(game)
        guard case .starting = player.phase else { return XCTFail("\(String(describing: player.phase))") }
    }

    /// "Save Game Settings" goes along with every new session, as it is set.
    func testGameSettingsAreSavedAsChosen() async throws {
        for on in [true, false] {
            settings.saveGameSettings = on
            nonisolated(unsafe) var asked: [String] = []
            StubProtocol.install { r in
                if r.httpMethod == "POST", r.url?.path == "/v2/session" { asked.append(Self.body(r)) }
                return nil
            }
            player.play(game)
            try await wait { !asked.isEmpty }
            for b in asked { XCTAssertTrue(b.contains("\"enablePersistingInGameSettings\":\(on)"), String(b.prefix(200))) }
            player.cancel()
        }
        settings.saveGameSettings = true
    }

    /// A session's body, which the loader hands over as a stream.
    private static func body(_ r: URLRequest) -> String {
        if let b = r.httpBody { return String(decoding: b, as: UTF8.self) }
        guard let s = r.httpBodyStream else { return "" }
        s.open()
        defer { s.close() }
        var all = Data(), part = [UInt8](repeating: 0, count: 4096)
        while case let n = s.read(&part, maxLength: part.count), n > 0 { all.append(contentsOf: part[0..<n]) }
        return String(decoding: all, as: UTF8.self)
    }

    /// Cancel stops the request in flight, which then fails. That brought the screen back.
    func testCancelDuringTheQueueStaysCancelled() async throws {
        StubProtocol.install { r in
            if r.httpMethod == "GET", r.url?.path == "/v2/session/q1" { Thread.sleep(forTimeInterval: 0.6) }
            return (200, #"{"requestStatus":{"statusCode":1},"session":{"sessionId":"q1","status":1,"seatSetupInfo":{"queuePosition":5}}}"#)
        }
        player.play(game)
        try await wait { self.player.phase == .queued(5) && StubProtocol.count("/v2/session/q1") > 0 }
        player.cancel()
        XCTAssertNil(player.phase)
        try await Task.sleep(for: .seconds(1.5))
        XCTAssertNil(player.phase)
        XCTAssertNil(player.session)
    }

    /// Try Again after "That session has ended" asked for the same session for ever.
    func testASessionThatIsOverIsLetGo() async throws {
        StubProtocol.install { _ in (404, "{}") }
        player.resume(ActiveSession(sessionId: "gone", appId: "100", base: "https://example.com/", host: "example.com"), game: game)
        try await wait { self.stopped }
        XCTAssertFalse(player.holdsSession)
    }

    /// With the network down, the TV client's 1080p isn't the answer to a 4K session.
    func testAnOutageDoesNotStepAResumedGameDown() async throws {
        StubProtocol.install { _ in nil }
        Player.remember("offline", route: .native, mode: (3840, 2160, 60))
        player.resume(ActiveSession(sessionId: "offline", appId: "100", base: "https://example.com/", host: "example.com"), game: game)
        try await wait { self.stopped }
        // Both places were looked at once and claimed once, as the native client only.
        XCTAssertEqual(StubProtocol.count("/v2/session/offline"), 4)
        XCTAssertTrue(player.holdsSession)
    }
}

/// Picking up and ending a session that its rig has forgotten and its region still keeps.
final class LeftSessionTests: XCTestCase {
    private let left = ActiveSession(sessionId: "left", appId: "100", base: "https://eu.cloudmatchbeta.nvidiagrid.net/", host: "rig.example.com")
    private let ask = LaunchRequest(appId: "100", width: 1920, height: 1080, fps: 60)

    private final class Seen: @unchecked Sendable {
        private let lock = NSLock()
        private var list: [String] = []
        func add(_ s: String) { lock.withLock { list.append(s) } }
        func count(_ s: String) -> Int { lock.withLock { list.filter { $0 == s }.count } }
    }

    private static func session(_ status: Int) -> (Int, String) {
        (200, #"{"requestStatus":{"statusCode":1},"session":{"sessionId":"left","status":\#(status)}}"#)
    }

    override func tearDown() { StubProtocol.install { _ in nil } }

    /// The first 404 used to be the end of it: "That session has ended", for a game that NVIDIA's
    /// own app could still go back to.
    func testAGameItsRigForgotIsResumedThroughItsRegion() async throws {
        let seen = Seen()
        StubProtocol.install { r in
            let place = r.url?.host == "rig.example.com" ? "rig" : "region"
            seen.add("\(r.httpMethod ?? "") \(place)")
            if place == "rig" { return (404, "{}") }
            // Left, then on its way back, then ready.
            let n = seen.count("GET region")
            return Self.session(r.httpMethod == "PUT" || n < 2 ? 5 : n == 2 ? 6 : 2)
        }
        let s = try await Cloudmatch { _ in "t" }.claim(left, ask)
        XCTAssertTrue(s.ready)
        XCTAssertEqual(s.controlBase, "https://eu.cloudmatchbeta.nvidiagrid.net")
        XCTAssertEqual(seen.count("PUT region"), 1)
    }

    /// After a crash the session still counts as playing, and the service won't resume it.
    func testAGameNobodyLeftIsConnectedTo() async throws {
        StubProtocol.install { r in
            r.httpMethod == "PUT"
                ? (400, #"{"requestStatus":{"statusCode":9,"statusDescription":"SESSION_NOT_PAUSED"}}"#)
                : Self.session(3)
        }
        let s = try await Cloudmatch { _ in "t" }.claim(left, ask)
        XCTAssertTrue(s.ready)
    }

    func testASessionNobodyKnowsHasEnded() async {
        StubProtocol.install { _ in (404, "{}") }
        do {
            _ = try await Cloudmatch { _ in "t" }.claim(left, ask)
            XCTFail("claimed a session that is over")
        } catch {
            XCTAssertEqual((error as? SessionError)?.gone, true)
        }
    }

    /// End Game took the rig's 404 for the end, and the game went on running.
    func testEndingAsksTheRegionToo() async {
        let seen = Seen()
        StubProtocol.install { r in
            let rig = r.url?.host == "rig.example.com"
            seen.add(rig ? "rig" : "region")
            return rig ? (404, "{}") : Self.session(7)
        }
        let done = await Cloudmatch { _ in "t" }.end(id: "left", bases: Cloudmatch.bases(left))
        XCTAssertTrue(done)
        XCTAssertEqual(seen.count("region"), 1)
    }

    /// A place that can't be reached may still have the game.
    func testAnEndNobodyConfirmedIsNotAnEnd() async {
        StubProtocol.install { r in r.url?.host == "rig.example.com" ? (404, "{}") : nil }
        let done = await Cloudmatch { _ in "t" }.end(id: "left", bases: Cloudmatch.bases(left))
        XCTAssertFalse(done)
    }
}
