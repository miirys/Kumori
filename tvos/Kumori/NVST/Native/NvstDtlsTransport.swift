import Darwin
import Foundation

/// A DTLS association carried on a UDP socket, driven continuously rather than once.
///
/// The seat cannot answer DTLS until ANNOUNCE has reached it — that is where it learns this
/// endpoint's bundle port, fingerprint and ICE credentials. The handshake therefore cannot be
/// completed inside the bring-up that *produces* those values: it runs here, and finishes whenever
/// the seat starts talking back. Waiting for it synchronously is a deadlock with a ten-second
/// timeout, which is exactly how it first failed against a live seat.
///
/// The socket carries two planes. SCTP rides *inside* DTLS, so its packets are written through the
/// record layer. SRTP audio runs *alongside* DTLS on the same port, already protected, so it is sent
/// raw and classified on the way in. Getting that backwards would encrypt an already-encrypted
/// stream, or hand ciphertext to the record layer.
///
/// Two drivers exist over the same primitives. `start()` is the production one: a receive loop on
/// its own queue. `completeHandshake(timeout:)` and `receive(timeout:)` drive the same state machine
/// inline, which is how two endpoints are tested against each other on loopback sockets. A transport
/// must use one or the other, never both.
///
/// Changed for Kumori: the socket is closed only once the receive loop has left it and no send is
/// using it, the loop runs at the audio's priority, and its buffer is reused. Before PLAY it can have the
/// rig time several sockets and go on by the best one (`findWay`); everything about that is under
/// "Several ways".
public final class NvstDtlsTransport: @unchecked Sendable {
    public enum TransportError: LocalizedError, Equatable {
        case socketUnavailable(String)
        case peerUnresolvable(String)
        case sendFailed(String)
        case receiveFailed(String)
        case handshakeFailed(String)
        case handshakeTimedOut

        public var errorDescription: String? {
            switch self {
            case .socketUnavailable(let reason): "The DTLS bundle socket is unusable: \(reason)"
            case .peerUnresolvable(let address): "The DTLS peer address \(address) is not a valid IPv4 literal."
            case .sendFailed(let reason): "The DTLS bundle could not send a datagram: \(reason)"
            case .receiveFailed(let reason): "The DTLS bundle could not receive a datagram: \(reason)"
            case .handshakeFailed(let reason): "The DTLS handshake failed: \(reason)"
            case .handshakeTimedOut: "The DTLS handshake did not complete before its deadline."
            }
        }
    }

    public static func profile(forOpenSSLName name: String) -> NVSTSrtpProfile? {
        switch name.uppercased() {
        case "SRTP_AEAD_AES_256_GCM": return .aeadAes256Gcm
        case "SRTP_AEAD_AES_128_GCM": return .aeadAes128Gcm
        case "SRTP_AES128_CM_SHA1_80": return .aesCm128HmacSha1_80
        case "SRTP_AES128_CM_SHA1_32": return .aesCm128HmacSha1_32
        default: return nil
        }
    }

    /// The bundle socket's STUN identity, without which the seat's front end has no route to its
    /// bundle service and never answers DTLS.
    public struct NattIdentity: Sendable {
        public let remoteUfrag: String
        public let localUfrag: String
        public let integrityKey: Data

        public init(remoteUfrag: String, localUfrag: String, integrityKey: Data) {
            self.remoteUfrag = remoteUfrag
            self.localUfrag = localUfrag
            self.integrityKey = integrityKey
        }
    }

    public var natt: NattIdentity?

    public let localAddress: String?
    public let localPort: UInt16

    /// Decrypted DTLS application data — the SCTP association.
    public var onApplicationData: (@Sendable (Data) -> Void)?
    /// SRTP audio that arrived alongside DTLS, still protected.
    public var onSecureAudio: (@Sendable (Data) -> Void)?
    public var onHandshakeComplete: (@Sendable () -> Void)?
    public var onHandshakeFailure: (@Sendable (Error) -> Void)?

    private let handshake: NvstDtlsHandshake
    private let descriptor: Int32
    /// The socket that everything goes out by: the first one, or a better one. Written on the receive
    /// loop, under `socketLock`.
    private var route: Int32
    /// The other one of those two, which is still read. The rig may send there all the same.
    private var spare: Int32 = -1
    private let peer: sockaddr_in
    private let lock = NSLock()
    private let handshakeLock = NSLock()
    private let queue = DispatchQueue(label: "io.opencg.opennow.nvst.bundle-socket", qos: .userInteractive)
    private var isClosed = false
    /// The receive loop is using the socket, so it closes it when it ends. Guarded by `lock`.
    private var loopIsRunning = false
    /// Held for each send and for the close. The number of a closed socket can already belong to
    /// something else by the time a send on another thread uses it.
    private let socketLock = NSLock()
    private var socketIsOpen = true
    private var closing: Bool { lock.withLock { isClosed } }
    /// Touched only by the driver that reads the socket.
    private var receiveBuffer = [UInt8](repeating: 0, count: 4096)
    private var receiveTimeout: TimeInterval = -1
    private var hasReportedCompletion = false
    private var hasFailed = false
    private var nextPunchAt = DispatchTime.now()
    private var _applicationDatagrams: UInt64 = 0

    /// DTLS application records delivered after the handshake — every one of these is an SCTP
    /// packet. Zero means the association is not exchanging anything, whatever its state says.
    public var applicationDatagrams: UInt64 {
        lock.lock(); defer { lock.unlock() }
        return _applicationDatagrams
    }

    /// The official client sends a Binding Request, then the ClientHello about 37 ms later; the
    /// seat's front end needs the punch to have established the route first. Before the handshake
    /// completes the ping is the ICE cadence, after it the slower keepalive.
    private static let punchInterval: TimeInterval = 0.027
    private static let keepAliveInterval: TimeInterval = 0.100
    private static let clientHelloDelay: TimeInterval = 0.035
    private static let punchBurst = 3

    public var isHandshakeComplete: Bool { handshakeLock.withLock { handshake.isConnected } }

    /// Takes ownership of `descriptor`, which the caller must not close afterwards.
    public init(handshake: NvstDtlsHandshake,
                descriptor: Int32,
                localAddress: String?,
                localPort: UInt16,
                peerAddress: String,
                peerPort: UInt16) throws {
        guard descriptor >= 0 else { throw TransportError.socketUnavailable("no descriptor") }
        var address = sockaddr_in()
        address.sin_family = sa_family_t(AF_INET)
        address.sin_port = peerPort.bigEndian
        guard inet_pton(AF_INET, peerAddress, &address.sin_addr) == 1 else {
            Darwin.close(descriptor)
            throw TransportError.peerUnresolvable(peerAddress)
        }
        self.handshake = handshake
        self.descriptor = descriptor
        self.route = descriptor
        self.peer = address
        self.localAddress = localAddress
        self.localPort = localPort
    }

    deinit { close() }

    /// Begins reading the socket. The handshake is driven from here, so it can complete the moment
    /// the seat starts answering — which is only after ANNOUNCE has gone out.
    public func start() {
        queue.async { [weak self] in
            guard let self else { return }
            sendPunch()
            // The route the punch opens is what lets the ClientHello be answered, so the handshake
            // is deliberately held back for the interval the official client uses.
            queue.asyncAfter(deadline: .now() + Self.clientHelloDelay) { [weak self] in
                guard let self, beginLoop() else { return }
                defer { endLoop() }
                do {
                    try advanceHandshake(received: nil)
                    runReceiveLoop()
                } catch {
                    reportFailure(error)
                }
            }
        }
    }

    /// The keying material, valid once the handshake has completed.
    public func exportedKeys() throws -> (keys: NvstBundleSrtpKeys, profile: NVSTSrtpProfile) {
        handshakeLock.lock()
        defer { handshakeLock.unlock() }
        guard handshake.isConnected else { throw TransportError.handshakeFailed("not connected") }
        guard let name = handshake.selectedSrtpProfileName else {
            throw TransportError.handshakeFailed("no SRTP profile was selected")
        }
        guard let profile = Self.profile(forOpenSSLName: name) else {
            throw TransportError.handshakeFailed("unrecognised SRTP profile \(name)")
        }
        let exported = try handshake.exportKeyingMaterial(length: NvstBundleSrtpKeys.exportedLength(for: profile))
        return (try NvstBundleSrtpKeys.split(exported, profile: profile), profile)
    }

    /// Writes through the record layer: SCTP rides inside DTLS.
    public func sendEncrypted(_ payload: Data) throws {
        noteQuestions(in: payload)
        guard let datagram = try handshakeLock.withLock({ try handshake.writeApplicationData(payload) }) else { return }
        try sendDatagram(datagram)
    }

    /// Writes straight to the socket: SRTP audio is already protected and runs beside DTLS.
    public func sendRaw(_ datagram: Data) throws {
        try sendDatagram(datagram)
    }

    public func close() {
        lock.lock()
        let closesHere = !isClosed && !loopIsRunning
        isClosed = true
        lock.unlock()
        if closesHere { closeSocket() }
    }

    /// Claims the socket for the receive loop, or says no because the transport is closed.
    private func beginLoop() -> Bool {
        lock.withLock {
            guard !isClosed else { return false }
            loopIsRunning = true
            return true
        }
    }

    private func endLoop() {
        lock.lock()
        loopIsRunning = false
        let closesHere = isClosed
        let unasked = search
        search = nil
        lock.unlock()
        unasked?.done(nil)
        if closesHere { closeSocket() }
    }

    private func closeSocket() {
        socketLock.lock()
        defer { socketLock.unlock() }
        guard socketIsOpen else { return }
        socketIsOpen = false
        Darwin.close(descriptor)
        let other = route == descriptor ? spare : route
        if other >= 0 { Darwin.close(other) }
    }

    // MARK: - Synchronous driver (loopback endpoints, and the handshake's own tests)

    /// Drives the handshake to completion, returning the SRTP keys both ends must agree on.
    public func completeHandshake(timeout: TimeInterval) throws -> NvstBundleSrtpKeys {
        let deadline = Date().addingTimeInterval(timeout)
        try advanceHandshake(received: nil)
        while !isHandshakeComplete {
            guard Date() < deadline else { throw TransportError.handshakeTimedOut }
            if let flight = handshakeLock.withLock({ handshake.retransmitWhenDue() }) { try sendDatagram(flight) }
            if let datagram = try receiveDatagram(timeout: 0.05) {
                try advanceHandshake(received: datagram)
            } else {
                try advanceHandshake(received: nil)
            }
        }
        return try exportedKeys().keys
    }

    /// Reads one application datagram, feeding the record layer whatever arrives first.
    public func receive(timeout: TimeInterval) throws -> Data? {
        let deadline = Date().addingTimeInterval(timeout)
        while Date() < deadline {
            if let datagram = try receiveDatagram(timeout: 0.05) {
                try deliver(datagram)
            } else if !isHandshakeComplete {
                try advanceHandshake(received: nil)
            }
            if isHandshakeComplete, let payload = try drainApplicationData() { return payload }
        }
        return nil
    }

    // MARK: - Receive loop

    private func runReceiveLoop() {
        while !closing {
            if failure() { return }
            // Retransmit on the DTLS clock even when nothing arrives: a lost flight is the common
            // case on a fresh NAT mapping and the timer is the only thing that recovers it.
            if !isHandshakeComplete, let flight = handshakeLock.withLock({ handshake.retransmitWhenDue() }) {
                try? sendDatagram(flight)
            }
            punchWhenDue()
            searchWhenAsked()
            watchWay()
            do {
                if let datagram = try receiveDatagram(timeout: 0.02) {
                    try deliver(datagram)
                } else if !isHandshakeComplete {
                    try advanceHandshake(received: nil)
                }
                if isHandshakeComplete { try drainApplicationData() }
            } catch {
                reportFailure(error)
                return
            }
        }
    }

    /// Classifies one datagram and routes it to the plane that owns it.
    private func deliver(_ datagram: Data) throws {
        switch NvstBundleDatagramDemux.classify(datagram) {
        case .dtls:
            guard !isHandshakeComplete else {
                try handshakeLock.withLock { try handshake.feedDatagram(datagram) }
                return
            }
            try advanceHandshake(received: datagram)
            guard isHandshakeComplete else { return }
            reportCompletionOnce()
        case .srtp(let audio):
            if spare >= 0 { media[readFrom == route ? 0 : 1] += datagram.count }
            onSecureAudio?(audio)
        case .stun:
            // The seat never pings back, so there is nothing to answer; the classification exists
            // so this is never handed to the record layer.
            break
        case .unknown:
            break
        }
    }

    /// Sends the burst when its cadence is due. Runs on the receive queue, so it shares the socket
    /// with the handshake without a separate timer.
    private func punchWhenDue() {
        guard natt != nil else { return }
        let now = DispatchTime.now()
        guard now >= nextPunchAt else { return }
        sendPunch()
        nextPunchAt = now + DispatchTimeInterval.nanoseconds(Int((isHandshakeComplete ? Self.keepAliveInterval : Self.punchInterval) * 1_000_000_000))
    }

    private func sendPunch(_ times: Int = NvstDtlsTransport.punchBurst) {
        guard let natt else { return }
        for _ in 0..<times {
            guard let request = NvstBundleNattPunch.request(remoteUfrag: natt.remoteUfrag,
                                                            localUfrag: natt.localUfrag,
                                                            remotePassword: natt.integrityKey,
                                                            transactionID: NvstBundleNattPunch.transactionID()) else { continue }
            try? sendDatagram(request)
        }
    }

    /// Drives the handshake and sends every flight it produces.
    ///
    /// `hasPendingInbound` is the whole reason this is a loop: a datagram carries a flight, OpenSSL
    /// consumes one record per call, and calling in once leaves the handshake one record short of
    /// finishing — a stall with nothing in the logs to explain it.
    private func advanceHandshake(received datagram: Data?) throws {
        handshakeLock.lock()
        defer { handshakeLock.unlock() }
        var flight = try handshake.handshakeStep(received: datagram)
        var iterations = 0
        while true {
            if let flight { try sendDatagram(flight) }
            guard !handshake.isConnected, handshake.hasPendingInbound, iterations < 64 else { return }
            iterations += 1
            flight = try handshake.handshakeStep(received: nil)
        }
    }

    /// Reads every application record available, forwarding each to `onApplicationData` and
    /// returning the first so the synchronous driver has a payload to hand back.
    @discardableResult
    private func drainApplicationData() throws -> Data? {
        var first: Data?
        while let payload = try handshakeLock.withLock({ try handshake.readApplicationData() }) {
            guard !payload.isEmpty else { continue }
            if isSearching { noteAnswers(in: payload) }
            lock.lock()
            _applicationDatagrams &+= 1
            lock.unlock()
            if first == nil { first = payload }
            onApplicationData?(payload)
        }
        return first
    }

    private func failure() -> Bool {
        lock.lock()
        defer { lock.unlock() }
        return hasFailed
    }

    private func reportCompletionOnce() {
        lock.lock()
        let shouldReport = !hasReportedCompletion
        if shouldReport { hasReportedCompletion = true }
        lock.unlock()
        guard shouldReport else { return }
        onHandshakeComplete?()
    }

    private func reportFailure(_ error: Error) {
        lock.lock()
        let firstFailure = !hasFailed
        hasFailed = true
        lock.unlock()
        guard firstFailure else { return }
        onHandshakeFailure?(error)
    }

    // MARK: - Socket

    private func sendDatagram(_ datagram: Data) throws {
        socketLock.lock()
        defer { socketLock.unlock() }
        guard socketIsOpen else { throw TransportError.sendFailed("the socket is closed") }
        let sent = datagram.withUnsafeBytes { bytes in
            withUnsafePointer(to: peer) { peerPointer in
                peerPointer.withMemoryRebound(to: sockaddr.self, capacity: 1) { address in
                    sendto(route, bytes.baseAddress, bytes.count, 0, address, socklen_t(MemoryLayout<sockaddr_in>.size))
                }
            }
        }
        guard sent == datagram.count else {
            throw TransportError.sendFailed(String(cString: strerror(errno)))
        }
    }

    private func receiveDatagram(timeout: TimeInterval) throws -> Data? {
        if spare >= 0 { return try receiveFromEither(timeout: timeout) }
        if timeout != receiveTimeout {
            var wait = timeval(tv_sec: Int(timeout), tv_usec: Int32((timeout - Double(Int(timeout))) * 1_000_000))
            setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &wait, socklen_t(MemoryLayout<timeval>.size))
            receiveTimeout = timeout
        }
        let read = receiveBuffer.withUnsafeMutableBytes { bytes in
            recv(descriptor, bytes.baseAddress, bytes.count, 0)
        }
        if read > 0 { return Data(receiveBuffer[0..<read]) }
        if read == 0 { return nil }
        guard errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR else {
            throw TransportError.receiveFailed(String(cString: strerror(errno)))
        }
        return nil
    }

    // MARK: - Several ways (added for Kumori)

    /// A search that was asked for: the sockets beside the first one, how to have the rig give a sign of
    /// life, and whom to tell.
    private struct Search {
        let others: [NvstUdpPortReservation]
        let beat: @Sendable () -> Void
        let done: @Sendable (WaysResult?) -> Void
    }
    /// Guarded by `lock`, as is what is asked and answered while it runs.
    private var search: Search?
    private var question: (number: Int, way: Int)?
    private var questions: [(mark: Data, number: Int, at: UInt64)] = []
    // Only on the receive loop.
    private var isSearching = false
    private var sockets: [Int32] = []
    private var reader = 0
    private var answers: [WayAnswer] = []
    private var readFrom: Int32 = -1
    /// Bytes of sound and pictures by the way in use and by the one that was left.
    private var media = [0, 0]
    private var watch: WayWatch?
    private var hasPlayed = false
    /// The pictures didn't come by the new way, so everything goes by the first one again.
    var onWayGivenUp: (@Sendable () -> Void)?

    /// Has the rig time the first socket and these, and goes on by the best (`WayChoice`). Once, when the
    /// channels are open and before PLAY. `done` is told nothing when the transport is not running.
    func findWay(among others: [NvstUdpPortReservation], beat: @escaping @Sendable () -> Void,
                 done: @escaping @Sendable (WaysResult?) -> Void) {
        let isTaken = lock.withLock {
            guard loopIsRunning, !isClosed, search == nil else { return false }
            search = Search(others: others, beat: beat, done: done)
            return true
        }
        if !isTaken { done(nil) }
    }

    /// PLAY went out. From here on it shows whether the pictures come the new way too.
    func played() { lock.withLock { hasPlayed = true } }

    private func searchWhenAsked() {
        guard isHandshakeComplete, let wanted = lock.withLock({ search }) else { return }
        sockets = [descriptor] + wanted.others.map { $0.takeDescriptor() }.filter { $0 >= 0 }
        for other in sockets.dropFirst() { _ = NvstMjolnirReceiver.growReceiveBuffer(other) }
        isSearching = true
        let result = WayChoice.run(Port(transport: self, beat: wanted.beat), ways: sockets.count)
        isSearching = false
        let chosen = sockets[result.chosen]
        socketLock.withLock {
            route = chosen
            spare = chosen == descriptor ? -1 : descriptor
        }
        for other in sockets where other != descriptor && other != chosen { Darwin.close(other) }
        sockets = []
        answers = []
        lock.withLock {
            search = nil
            question = nil
            questions = []
        }
        wanted.done(result)
    }

    /// The receive loop, as `WayChoice` sees it.
    private final class Port: WaysPort {
        private let transport: NvstDtlsTransport
        private let beat: @Sendable () -> Void

        init(transport: NvstDtlsTransport, beat: @escaping @Sendable () -> Void) {
            self.transport = transport
            self.beat = beat
        }
        var now: Double { NvstDtlsTransport.milliseconds }
        var isOver: Bool { transport.closing || transport.failure() }
        func ask(_ way: Int, question: Int, openings: Int) {
            transport.lock.withLock { transport.question = (question, way) }
            transport.socketLock.withLock { transport.route = transport.sockets[way] }
            transport.sendPunch(openings)
            beat()
        }
        func next(until: Double) -> WayAnswer? {
            while transport.answers.isEmpty {
                let left = until - now
                guard left > 0, !isOver else { return nil }
                transport.readAll(waiting: Int32(left.rounded(.up)))
            }
            return transport.answers.removeFirst()
        }
    }

    private static var milliseconds: Double { Double(DispatchTime.now().uptimeNanoseconds) / 1_000_000 }

    /// Waits for any of the sockets and reads what has come.
    private func readAll(waiting: Int32) {
        var all = sockets.map { pollfd(fd: $0, events: Int16(POLLIN), revents: 0) }
        guard poll(&all, nfds_t(all.count), waiting) > 0 else { return }
        for (way, one) in all.enumerated() where one.revents != 0 {
            reader = way
            for _ in 0..<64 {
                guard let datagram = readNow(one.fd) else { break }
                do {
                    try deliver(datagram)
                    try drainApplicationData()
                } catch {
                    reportFailure(error)
                    return
                }
            }
        }
    }

    private func readNow(_ socket: Int32) -> Data? {
        let read = receiveBuffer.withUnsafeMutableBytes { recv(socket, $0.baseAddress, $0.count, MSG_DONTWAIT) }
        readFrom = socket
        return read > 0 ? Data(receiveBuffer[0..<read]) : nil
    }

    private func receiveFromEither(timeout: TimeInterval) throws -> Data? {
        if let datagram = readNow(route) ?? readNow(spare) { return datagram }
        var both = [route, spare].map { pollfd(fd: $0, events: Int16(POLLIN), revents: 0) }
        guard poll(&both, 2, Int32(timeout * 1000)) > 0 else { return nil }
        return readNow(route) ?? readNow(spare)
    }

    private func watchWay() {
        guard spare >= 0, route != descriptor, lock.withLock({ hasPlayed }) else { return }
        let now = Self.milliseconds / 1000
        guard var watch else {
            media = [0, 0]
            self.watch = WayWatch(now: now)
            return
        }
        let goesBack = watch.shouldGoBack(now: now, used: media[0], left: media[1])
        self.watch = watch
        guard goesBack else { return }
        socketLock.withLock { (route, spare) = (spare, route) }
        sendPunch()
        onWayGivenUp?()
    }

    /// SCTP's own question for a sign of life carries a mark, and the answer repeats it. So each answer is
    /// known for what it is, wherever and whenever it comes.
    private func noteQuestions(in packet: Data) {
        lock.withLock {
            guard let question else { return }
            for mark in NvstSctpHeartbeat.marks(in: packet, .question) {
                questions.append((mark, question.number, DispatchTime.now().uptimeNanoseconds))
            }
        }
    }

    private func noteAnswers(in packet: Data) {
        let now = DispatchTime.now().uptimeNanoseconds
        for mark in NvstSctpHeartbeat.marks(in: packet, .answer) {
            let asked = lock.withLock {
                questions.firstIndex { $0.mark == mark }.map { questions.remove(at: $0) }
            }
            guard let asked else { continue }
            answers.append(WayAnswer(question: asked.number, way: reader, took: Double(now - asked.at) / 1_000_000))
        }
    }
}
