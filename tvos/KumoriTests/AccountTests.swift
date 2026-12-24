import XCTest
@testable import Kumori

/// Answers every request from memory, so the sign-in can be tested without NVIDIA.
final class StubProtocol: URLProtocol {
    /// The status and body for a request, or nil for a network that is down.
    nonisolated(unsafe) static var answer: (URLRequest) -> (Int, String)? = { _ in nil }
    nonisolated(unsafe) static var paths: [String] = []
    private static let lock = NSLock()

    static func install(_ a: @escaping (URLRequest) -> (Int, String)?) {
        answer = a
        paths = []
        let c = URLSessionConfiguration.ephemeral
        c.protocolClasses = [StubProtocol.self]
        HTTP.session = URLSession(configuration: c)
    }

    static func count(_ path: String) -> Int { lock.withLock { paths.filter { $0 == path }.count } }

    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func stopLoading() {}

    override func startLoading() {
        Self.lock.withLock { Self.paths.append(request.url?.path ?? "") }
        guard let (code, body) = Self.answer(request), let url = request.url,
              let r = HTTPURLResponse(url: url, statusCode: code, httpVersion: "HTTP/1.1", headerFields: nil) else {
            client?.urlProtocol(self, didFailWithError: URLError(.notConnectedToInternet))
            return
        }
        client?.urlProtocol(self, didReceive: r, cacheStoragePolicy: .notAllowed)
        client?.urlProtocol(self, didLoad: Data(body.utf8))
        client?.urlProtocolDidFinishLoading(self)
    }
}

/// When the sign-in is renewed, and what does and doesn't end it.
@MainActor
final class ServiceTokenTests: XCTestCase {
    private func model(expiresIn: TimeInterval, client: String? = "client", user: String? = "user-1") -> AppModel {
        let app = AppModel()
        var s = AppModel.FixtureState()
        s.tokens = Tokens(access: "old", refresh: nil, id: nil, expiresAt: Date().addingTimeInterval(expiresIn), client: client, user: user)
        app.applyFixture(s)
        return app
    }

    private static let renewed = #"{"access_token":"new","expires_in":86400}"#

    func testAWorkingTokenIsUsedAsItIs() async throws {
        StubProtocol.install { _ in nil }
        let app = model(expiresIn: 3600)
        let token = try await app.serviceToken()
        XCTAssertEqual(token, "old")
        XCTAssertEqual(StubProtocol.count("/token"), 0)
    }

    func testRequestsThatNeedARenewalShareOne() async throws {
        StubProtocol.install { $0.url?.path == "/token" ? (200, Self.renewed) : (500, "{}") }
        let app = model(expiresIn: -10)
        async let a = app.serviceToken()
        async let b = app.serviceToken()
        async let c = app.serviceToken(force: true)
        let all = try await [a, b, c]
        XCTAssertEqual(all, ["new", "new", "new"])
        XCTAssertEqual(StubProtocol.count("/token"), 1)
        // Refused again straight after: a second renewal wouldn't change anything.
        _ = try await app.serviceToken(force: true)
        XCTAssertEqual(StubProtocol.count("/token"), 1)
    }

    /// The renewed sign-in has no ID token, and its access token can't be read. The account
    /// is still known, or the next renewal would have nothing to renew with.
    func testARenewalWithoutAnIDTokenKeepsTheAccount() async throws {
        StubProtocol.install { $0.url?.path == "/token" ? (200, Self.renewed) : (500, "{}") }
        let app = model(expiresIn: -10)
        _ = try await app.serviceToken()
        XCTAssertEqual(app.profile?.userId, "user-1")
        XCTAssertTrue(app.signedIn)
    }

    func testARefusedRenewalSignsOutOnceExpired() async {
        StubProtocol.install { $0.url?.path == "/token" ? (400, #"{"error":"invalid_grant"}"#) : (500, "{}") }
        let app = model(expiresIn: -10)
        // Both wait for the same renewal, and both are told the sign-in is over.
        async let a = Self.code { try await app.serviceToken() }
        async let b = Self.code { try await app.serviceToken() }
        let codes = await [a, b]
        XCTAssertEqual(codes, [401, 401])
        XCTAssertFalse(app.signedIn)
        XCTAssertNotNil(app.signInNote)
    }

    func testARefusedRenewalKeepsATokenThatStillWorks() async throws {
        StubProtocol.install { $0.url?.path == "/token" ? (400, "{}") : (500, "{}") }
        let app = model(expiresIn: 200)
        async let a = app.serviceToken()
        async let b = app.serviceToken()
        let both = try await [a, b]
        XCTAssertEqual(both, ["old", "old"])
        XCTAssertTrue(app.signedIn)
    }

    func testAnOutageNeverSignsOut() async {
        for answer in [(503, "{}"), (429, "{}"), nil] as [(Int, String)?] {
            StubProtocol.install { _ in answer }
            let app = model(expiresIn: -10)
            _ = try? await app.serviceToken()
            XCTAssertTrue(app.signedIn, "\(answer?.0 ?? 0)")
        }
    }

    private static func code(_ work: () async throws -> String) async -> Int {
        do { _ = try await work(); return 200 } catch { return (error as? APIError)?.code ?? -1 }
    }
}

/// A session being ended stays off Home and holds the next launch back, but only until it is over.
@MainActor
final class EndingTests: XCTestCase {
    private func model() throws -> (AppModel, ActiveSession) {
        let app = AppModel()
        var s = AppModel.FixtureState()
        let session = ActiveSession(sessionId: "s1", appId: "g1", base: "https://example.com/", host: nil)
        s.sessions = [session]
        app.applyFixture(s)
        return (app, session)
    }

    func testAnEndThatIsOverNoLongerHoldsLaunchesBack() throws {
        let (app, s) = try model()
        app.hideWhileEnding(s.sessionId)
        XCTAssertTrue(app.isEnding)
        XCTAssertTrue(app.sessions.isEmpty)
        app.doneEnding(s.sessionId)
        XCTAssertFalse(app.isEnding)
        // The server still lists it, so it can be ended again.
        XCTAssertEqual(app.sessions, [s])
    }

    func testASessionWindingDownStaysHidden() throws {
        let (app, s) = try model()
        app.hideWhileEnding(s.sessionId)
        app.windingDown(s.sessionId)
        app.doneEnding(s.sessionId)
        XCTAssertFalse(app.isEnding)
        XCTAssertTrue(app.sessions.isEmpty)
    }

    func testASessionWithoutAGameIdMatchesNoGame() {
        let app = AppModel()
        var s = AppModel.FixtureState()
        s.library = [Game(J(["id": "g1", "title": "One", "variants": [["appStore": "STEAM"]]]))!]
        s.sessions = [ActiveSession(sessionId: "s1", appId: "", base: "https://example.com/", host: nil)]
        app.applyFixture(s)
        XCTAssertNil(app.game(for: app.sessions[0]))
        XCTAssertNil(app.session(for: app.library[0]))
    }
}
