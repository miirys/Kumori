import Foundation

/// The WebSocket that sets up the stream: the rig sends its offer and network candidates, we
/// send our answer and ours. Messages between the two peers ride inside `peer_msg`
/// envelopes, and anything with an `ackid` is acknowledged.
final class Signaling: NSObject, URLSessionWebSocketDelegate {
    var onOpen: () -> Void = {}
    var onOffer: (String) -> Void = { _ in }
    var onCandidate: (_ sdp: String, _ mid: String?, _ index: Int) -> Void = { _, _, _ in }
    var onClosed: (SignalingClose) -> Void = { _ in }
    /// A message couldn't be sent. Reported once per failure; the socket's close follows.
    var onSendFailed: () -> Void = {}

    private let url: String
    private let sessionId: String
    private let resolution: String
    /// New for every sign-in: the server won't take a second one under a name it dropped.
    private let peerName: String
    /// Extra query and subprotocols the session listed with its signaling entry.
    private let extraQuery: String
    private let extraProtocols: [String]
    /// Which sign-in of the stream this is, for the log.
    private let attempt: Int
    private var received = 0

    private var selfId = 0
    private var rigId = 1
    private var ack = 0
    private var closed = false
    private var task: URLSessionWebSocketTask?
    private var session: URLSession?
    private var beat: DispatchSourceTimer?
    private let queue = DispatchQueue(label: "kumori.signaling")

    init(url: String, sessionId: String, resolution: String, peerName: String, extraQuery: String = "", extraProtocols: [String] = [], attempt: Int = 1) {
        self.url = url
        self.sessionId = sessionId
        self.resolution = resolution
        self.peerName = peerName
        self.extraQuery = extraQuery
        self.extraProtocols = extraProtocols
        self.attempt = attempt
    }

    /// On this object's own queue, where `close()` runs too. A socket opened after the close
    /// had nobody left to shut it, and its session kept this object with it.
    func connect() {
        queue.async { if !self.closed { self.open() } }
    }

    private func open() {
        guard let address = SignIn.url(base: url, peerName: peerName, sessionId: sessionId, extraQuery: extraQuery), let u = URL(string: address) else {
            SignalingLog.note(attempt, "bad address \(SignalingLog.safe(url))")
            onClosed(.badAddress)
            return
        }
        SignalingLog.note(attempt, "connecting \(SignalingLog.safe(address)) resolution=\(resolution) extraQuery=\(extraQuery.isEmpty ? "no" : "yes") extraProtocols=\(extraProtocols.count)")
        var r = URLRequest(url: u)
        r.setValue("https://play.geforcenow.com", forHTTPHeaderField: "Origin")
        r.setValue("Mozilla/5.0 (Windows NT 10.0; Win64; x64) Chrome/131.0.0.0 Safari/537.36", forHTTPHeaderField: "User-Agent")
        r.setValue(SignIn.subprotocols(sessionId: sessionId, extra: extraProtocols), forHTTPHeaderField: "Sec-WebSocket-Protocol")
        let q = OperationQueue()
        q.underlyingQueue = queue
        let s = URLSession(configuration: .ephemeral, delegate: self, delegateQueue: q)
        session = s
        let t = s.webSocketTask(with: r)
        task = t
        t.resume()
        receive()
    }

    func urlSession(_ session: URLSession, webSocketTask: URLSessionWebSocketTask, didOpenWithProtocol protocol: String?) {
        // Closed while it was still opening: nothing here may start again.
        guard !closed else { return }
        // The server must echo the session subprotocol; "none" here means it didn't take it.
        SignalingLog.note(attempt, "open, subprotocol \(`protocol`.map { $0.hasPrefix("x-nv-sessionid.") ? "x-nv-sessionid.…" : String($0.prefix(40)) } ?? "none")")
        // The rig only sends its offer once it has our peer information.
        sendPeerInfo("open")
        startBeat()
        onOpen()
    }

    func urlSession(_ session: URLSession, webSocketTask: URLSessionWebSocketTask, didCloseWith closeCode: URLSessionWebSocketTask.CloseCode, reason: Data?) {
        SignalingLog.note(attempt, "closed by server, code \(closeCode.rawValue), reason \(reason.flatMap { String(data: $0, encoding: .utf8) }?.prefix(60) ?? "none"), after \(received) messages")
        finish(.socket(reason.flatMap { String(data: $0, encoding: .utf8) }.flatMap { $0.isEmpty ? nil : $0 } ?? "code \(closeCode.rawValue)"))
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        if let error {
            let e = error as NSError
            let http = (task.response as? HTTPURLResponse)?.statusCode
            SignalingLog.note(attempt, "failed: \(e.domain) \(e.code) http=\(http.map(String.init) ?? "-") \(e.localizedDescription.prefix(80)), after \(received) messages")
            finish(.socket(error.localizedDescription))
        }
    }

    private func receive() {
        task?.receive { [weak self] result in
            guard let self else { return }
            self.queue.async {
                switch result {
                case .failure(let e):
                    self.finish(.socket(e.localizedDescription))
                case .success(let m):
                    // Text frames normally, but a JSON body in a binary frame means the same.
                    var text: String?
                    switch m {
                    case .string(let s): text = SignalingEnvelope.text(string: s, data: nil)
                    case .data(let d): text = SignalingEnvelope.text(string: nil, data: d)
                    @unknown default: text = nil
                    }
                    if let text { self.handle(text) }
                    if !self.closed { self.receive() }
                }
            }
        }
    }

    private func handle(_ text: String) {
        received += 1
        SignalingLog.note(attempt, "in #\(received): \(SignalingEnvelope.summary(text, selfName: peerName))")
        guard let e = SignalingEnvelope.parse(text) else { return }
        // The server answers our sign-in with our registration, which carries the id it gave us.
        // Tell it our peer information again under that id, as OpenNOW-Mac does: until then
        // our first message named us peer 0.
        if e.peerInfoName == peerName, let id = e.peerInfoId, id != selfId {
            selfId = id
            sendPeerInfo("assigned id \(id)")
        }
        if let id = e.ackId {
            let fromSelf = e.peerInfoId != nil && e.peerInfoId == selfId
            if !fromSelf { send(["ack": id]) }
        }
        if let error = e.error {
            // The server dropped this peer: nothing more will come on this socket.
            finish(SignalingClose.from(error: error))
            return
        }
        if e.heartbeat {
            send(["hb": 1])
            return
        }
        if let from = e.from { rigId = from }
        if e.bye {
            finish(.bye)
            return
        }
        if let sdp = e.offer {
            onOffer(sdp)
        } else if let c = e.candidate {
            onCandidate(c.sdp, c.mid, c.index)
        }
    }

    private func sendPeerInfo(_ why: String) {
        send(SignIn.peerInfo(ack: nextAck(), id: selfId, name: peerName, resolution: resolution))
        SignalingLog.note(attempt, "sent peer_info (\(why)) id=\(selfId)")
    }

    private func nextAck() -> Int {
        ack += 1
        return ack
    }

    private func peer(_ msg: [String: Any]) {
        queue.async {
            self.send(["peer_msg": ["from": self.selfId, "to": self.rigId, "msg": jsonString(msg)] as [String: Any], "ackid": self.nextAck()])
        }
    }

    func sendAnswer(sdp: String, nvst: String) {
        SignalingLog.note(attempt, "sending answer, \(sdp.utf8.count) bytes, to peer \(rigId)")
        peer(["type": "answer", "sdp": sdp, "nvstSdp": nvst])
    }

    func sendCandidate(_ sdp: String, mid: String?, index: Int) {
        peer(["candidate": sdp, "sdpMid": mid ?? NSNull(), "sdpMLineIndex": index])
    }

    func requestKeyframe(_ reason: String) {
        peer(["type": "request_keyframe", "reason": reason, "backlogFrames": 0, "attempt": 1])
    }

    private func send(_ object: [String: Any]) {
        guard !closed else { return }
        task?.send(.string(jsonString(object))) { [weak self] error in
            guard let error, let self else { return }
            SignalingLog.note(self.attempt, "send failed: \((error as NSError).code)")
            self.queue.async { if !self.closed { self.onSendFailed() } }
        }
    }

    /// The heartbeat starts and stops on this object's own queue, like everything else that
    /// looks at `closed`, so it can't be started after the end.
    private func startBeat() {
        guard !closed, beat == nil else { return }
        let t = DispatchSource.makeTimerSource(queue: queue)
        t.schedule(deadline: .now() + 5, repeating: 5)
        t.setEventHandler { [weak self] in self?.send(["hb": 1]) }
        t.resume()
        beat = t
    }

    private func stopBeat() {
        beat?.cancel()
        beat = nil
    }

    private func finish(_ reason: SignalingClose) {
        guard !closed else { return }
        closed = true
        stopBeat()
        session?.invalidateAndCancel()
        onClosed(reason)
    }

    func close() {
        queue.async {
            guard !self.closed else { return }
            self.closed = true
            self.stopBeat()
            self.task?.cancel(with: .normalClosure, reason: nil)
            self.session?.invalidateAndCancel()
        }
    }
}
