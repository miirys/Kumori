import Darwin
import XCTest
@testable import Kumori

/// What is left behind once a stream or a measurement ends. Each of these opens the real thing
/// against an address on this machine and then checks that it was freed.
@MainActor
final class LifetimeTests: XCTestCase {
    /// Waits for something to become true, giving other threads and the main run loop their turn.
    private func wait(_ seconds: Double = 8, until done: () -> Bool) async -> Bool {
        let end = Date().addingTimeInterval(seconds)
        while Date() < end {
            if done() { return true }
            try? await Task.sleep(nanoseconds: 50_000_000)
        }
        return done()
    }

    private struct Watch { weak var object: AnyObject? }

    /// Files and sockets this process has open.
    private func openDescriptors() -> Int {
        (0..<min(Int32(getdtablesize()), 4096)).filter { fcntl($0, F_GETFD) != -1 }.count
    }

    // MARK: The display's rate

    func testAMeasurementStopsWhenItsScreenIsClosed() async {
        var probe: DisplayProbe? = DisplayProbe()
        probe?.measure()
        let link = Watch(object: probe?.link)
        XCTAssertNotNil(link.object)
        probe = nil
        let stopped = await wait { link.object == nil }
        XCTAssertTrue(stopped, "the display link is still running")
    }

    // MARK: WebRTC

    private func signaling() -> Signaling {
        Signaling(url: "wss://127.0.0.1:9/nvst/", sessionId: "test", resolution: "1920x1080", peerName: "peer-1")
    }

    func testASocketClosedBeforeItOpensIsFreed() async {
        var s: Signaling? = signaling()
        let watch = Watch(object: s)
        s?.close()
        s?.connect()
        s = nil
        let freed = await wait { watch.object == nil }
        XCTAssertTrue(freed)
    }

    private func webStream() -> StreamEngine {
        let session = CloudSession(
            id: "test", status: 2, queuePosition: nil, controlBase: "https://127.0.0.1:9", serverIp: "127.0.0.1",
            signalingUrl: "wss://127.0.0.1:9/nvst/", media: nil,
            ice: [IceSpec(urls: ["stun:127.0.0.1:9"], username: nil, credential: nil)],
            gpu: nil, width: 1920, height: 1080, fps: 60)
        return StreamEngine(session: session, config: StreamConfig(width: 1920, height: 1080, fps: 60, maxKbps: 20_000, codec: "AUTO"))
    }

    func testAWebStreamIsFreedAtWhateverPointItIsClosed() async {
        for pause in [0, 20, 300] as [UInt64] {
            var engine: StreamEngine? = webStream()
            let watch = Watch(object: engine)
            engine?.start()
            try? await Task.sleep(nanoseconds: pause * 1_000_000)
            engine?.close()
            engine?.close()
            engine = nil
            let freed = await wait { watch.object == nil }
            XCTAssertTrue(freed, "still held after closing at \(pause) ms")
        }
    }

    // MARK: The native stream

    func testANativeStreamClosedWhileConnectingIsFreedWithItsPictures() async {
        var feed: PictureFeed? = PictureFeed()
        let options = NativeStreamOptions(sessionID: "test", endpoints: ["rtsps://127.0.0.1:9"], width: 3840, height: 2160,
                                          fps: 60, codec: .h265, bitrateKbps: 50_000)
        var engine: NativeEngine? = NativeEngine(options: options, feed: feed!)
        let held = [Watch(object: engine), Watch(object: feed)]
        engine?.start()
        try? await Task.sleep(nanoseconds: 100_000_000)
        let ending = engine?.close()
        await ending?.value
        engine = nil
        feed = nil
        let freed = await wait { held.allSatisfy { $0.object == nil } }
        XCTAssertTrue(freed, "engine held: \(held[0].object != nil), pictures held: \(held[1].object != nil)")
    }

    private func handoff(port: UInt16, fingerprint: String?) -> NVSTVideoHandoff {
        NVSTVideoHandoff(
            clientUDPPort: 0, videoPeerIP: "127.0.0.1", videoPeerPort: port, srtpProfile: .aeadAes256Gcm8,
            srtpAESKey: Data(count: 32), srtpSalt: Data(count: 12), codec: .hevc, rtpPayloadType: 96, rtpSSRC: 1,
            reorderWindowPackets: 64, maxAccessUnitBytes: 1 << 20, timeoutMilliseconds: 1000, pingVersion: nil,
            pingPayload: "", mjolnirUDPPort: nil,
            iceCredentials: NVSTHandoffIceCredentials(
                localUsernameFragment: "local", localPassword: "localpassword0123456789",
                remoteUsernameFragment: "remote", remotePassword: "remotepassword0123456789",
                remoteDTLSFingerprint: fingerprint))
    }

    /// Backing out of a launch closes the bundle while it is being prepared. Its socket and
    /// thread used to run from then until the app was closed.
    func testABundleClosedBeforeItIsReadyLeavesNoSocketOpen() async throws {
        let before = openDescriptors()
        var bundles: [Watch] = []
        for _ in 0..<20 {
            let bundle = NvstNativeBundle(handoff: handoff(port: 9, fingerprint: nil), identity: try NvstDtlsIdentity(),
                                          startsAudioDevice: false)
            bundles.append(Watch(object: bundle))
            bundle.close()
            do {
                _ = try await bundle.prepare(microphone: nil, audioChannelCount: 2)
                XCTFail("a closed bundle was prepared")
            } catch {}
        }
        let freed = await wait { bundles.allSatisfy { $0.object == nil } && self.openDescriptors() < before + 10 }
        XCTAssertTrue(freed, "\(bundles.filter { $0.object != nil }.count) bundles held, descriptors \(before) then \(openDescriptors())")
    }

    /// The whole of it: a rig's end on this machine, the handshake, the channels, then the close.
    func testABundleThatConnectedIsFreedWhenItCloses() async throws {
        let before = openDescriptors()
        var held: [Watch] = []
        for i in 0..<8 { held += try await connectAndClose(asking: i < 2) }
        let freed = await wait { held.allSatisfy { $0.object == nil } && self.openDescriptors() < before + 6 }
        XCTAssertTrue(freed, "\(held.filter { $0.object != nil }.count) of \(held.count) held, descriptors \(before) then \(openDescriptors())")
    }

    private final class Flag: @unchecked Sendable {
        private let lock = NSLock()
        private var isSet = false
        var value: Bool { lock.withLock { isSet } }
        func set() { lock.withLock { isSet = true } }
    }

    private func connectAndClose(asking: Bool) async throws -> [Watch] {
        let rigIdentity = try NvstDtlsIdentity()
        let rigSocket = try NvstUdpPortReservation.bindEphemeral()
        let connected = Flag()
        let bundle = NvstNativeBundle(handoff: handoff(port: rigSocket.port, fingerprint: rigIdentity.fingerprint),
                                      identity: try NvstDtlsIdentity(), startsAudioDevice: false,
                                      logger: { if $0.contains("DTLS established") { connected.set() } })
        let identity = try await bundle.prepare(microphone: nil, audioChannelCount: 2)

        let handshake = try NvstDtlsHandshake(role: .server, identity: rigIdentity, expectedPeerFingerprint: nil)
        let rig = try NvstDtlsTransport(handshake: handshake, descriptor: rigSocket.takeDescriptor(), localAddress: nil,
                                        localPort: rigSocket.port, peerAddress: "127.0.0.1", peerPort: identity.bundlePort)
        rig.start()
        let ready = await wait { connected.value }
        XCTAssertTrue(ready, "the two ends never connected")
        // Long enough for the bundle's own channels to start being set up.
        try await Task.sleep(nanoseconds: 100_000_000)
        // This rig has no channels to answer on, so the sockets that were tried go again.
        if asking {
            let found = await bundle.findWay()
            XCTAssertEqual(found?.outcome, .silent)
            XCTAssertEqual(found?.chosen, 0)
        }
        bundle.close()
        rig.close()
        let late = await bundle.findWay()
        XCTAssertNil(late, "a closed bundle has nobody to ask")
        return [Watch(object: bundle), Watch(object: rig), Watch(object: handshake)]
    }
}
