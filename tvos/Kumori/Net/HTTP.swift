import Foundation

struct APIError: LocalizedError {
    let message: String
    var code = 0
    var errorDescription: String? { message }
}

enum HTTP {
    #if DEBUG
    /// The tests put a session here that answers from memory.
    nonisolated(unsafe) static var session = makeSession()
    #else
    static let session = makeSession()
    #endif

    private static func makeSession() -> URLSession {
        let c = URLSessionConfiguration.ephemeral
        c.timeoutIntervalForRequest = 20
        c.httpCookieStorage = nil
        return URLSession(configuration: c)
    }

    static func request(_ url: String, method: String = "GET", headers: [String: String] = [:], body: Data? = nil) throws -> URLRequest {
        guard let u = URL(string: url) else { throw APIError(message: "Bad address: \(url)") }
        var r = URLRequest(url: u)
        r.httpMethod = method
        r.httpBody = body
        for (k, v) in headers { r.setValue(v, forHTTPHeaderField: k) }
        return r
    }

    /// Sends a request and returns the status code with the decoded body.
    static func send(_ r: URLRequest) async throws -> (Int, J) {
        let (data, response) = try await session.data(for: r)
        return ((response as? HTTPURLResponse)?.statusCode ?? 0, J(data: data))
    }

    /// Like `send`, but anything other than a 2xx answer is an error.
    static func json(_ r: URLRequest) async throws -> J {
        let (code, j) = try await send(r)
        if code == 401 { throw APIError(message: "Your sign-in has expired. Sign out in Settings and sign in again.", code: code) }
        // By the time a 403 reaches the screen the sign-in has already been renewed.
        if code == 403 { throw APIError(message: "GeForce NOW refused the request. Try again later. (Error 403)", code: code) }
        guard (200..<300).contains(code) else { throw APIError(message: "NVIDIA\u{2019}s servers returned error \(code). Try again in a moment.", code: code) }
        guard j.exists else { throw APIError(message: "NVIDIA sent an answer Kumori couldn\u{2019}t read. Try again.") }
        return j
    }

    /// `json` for a request that changes nothing: asked once more after a moment when the
    /// connection dropped or the server stumbled. The first request after the Apple TV wakes
    /// often goes out on a connection that died while it slept.
    static func read(_ r: URLRequest) async throws -> J {
        do {
            return try await json(r)
        } catch let e where isPassing(e) {
            try await Task.sleep(nanoseconds: 700_000_000)
            return try await json(r)
        }
    }

    /// A failure that is often gone a moment later. A timeout isn't one: it has already
    /// taken 20 seconds.
    static func isPassing(_ e: Error) -> Bool {
        if let e = e as? APIError { return e.code >= 500 }
        switch (e as? URLError)?.code {
        case .networkConnectionLost, .cannotConnectToHost, .dnsLookupFailed: return true
        default: return false
        }
    }

    static func form(_ fields: [(String, String)]) -> Data {
        var allowed = CharacterSet.alphanumerics
        allowed.insert(charactersIn: "-._~")
        let pairs = fields.map { k, v in
            "\(k.addingPercentEncoding(withAllowedCharacters: allowed) ?? k)=\(v.addingPercentEncoding(withAllowedCharacters: allowed) ?? v)"
        }
        return Data(pairs.joined(separator: "&").utf8)
    }
}
