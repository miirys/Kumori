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
        // The session was looked at once and claimed once, as the native client only.
        XCTAssertEqual(StubProtocol.count("/v2/session/offline"), 2)
        XCTAssertTrue(player.holdsSession)
    }
}
