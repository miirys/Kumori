import XCTest
@testable import Kumori

/// The native receiver's endpoints and ANNOUNCE, for a 4K60 HEVC SDR session. The receiver is
/// OpenNOW's (Lacrowx/OpenNOW at 445865e, MIT); these pin what Kumori relies on.
final class NativeStreamTests: XCTestCase {
    /// The rig's own rtsps address is used exactly as given: scheme, host, port and path.
    func testAnAdvertisedRtspsEndpointIsKeptAsItIs() {
        let given = "rtsps://203.0.113.9:322/nvst/abc"
        let got = NvstRtspEndpoints.collect(
            connections: [["usage": 14, "port": 49_005, "ip": "203.0.113.9"],
                          ["usage": 16, "appLevelProtocol": 6, "port": 322, "resourcePath": given]],
            fallbackHost: nil, allowsAssumedControlPort: false)
        XCTAssertEqual(got.first, given)
        XCTAssertFalse(got.contains { $0.hasPrefix("wss") })
    }

    /// A control entry with no path (usage 16, protocol 6, port 322) becomes rtsps on :322.
    func testATaggedControlEntryBecomesRtspsOnItsPort() {
        let got = NvstRtspEndpoints.collect(
            connections: [["usage": 16, "appLevelProtocol": 6, "port": 322, "ip": "203.0.113.9"]],
            fallbackHost: nil, allowsAssumedControlPort: false)
        XCTAssertEqual(got, ["rtsps://203.0.113.9:322"])
    }

    /// Nothing is made up when the session lists no control entry.
    func testNoEndpointIsInvented() {
        let got = NvstRtspEndpoints.collect(
            connections: [["usage": 14, "port": 49_005, "ip": "203.0.113.9"]],
            fallbackHost: "203.0.113.9", allowsAssumedControlPort: false)
        XCTAssertEqual(got, [])
    }

    func testThe4KAnnounceAsksForTheModeAndCodec() {
        var options = NvstRtspSdp.AnnounceOptions(codec: .hevc)
        options.resolution = "3840x2160"
        options.fps = 60
        let (depth, chroma) = NvstRtspSdp.colorFormat(forColorQuality: "8bit_420")
        options.bitDepth = depth
        options.chromaFormat = chroma
        let lines = NvstRtspSdp.buildAnnounceSdp(options).components(separatedBy: "\r\n")
        XCTAssertTrue(lines.contains("a=x-nv-video[0].clientViewportWd:3840"))
        XCTAssertTrue(lines.contains("a=x-nv-video[0].clientViewportHt:2160"))
        XCTAssertTrue(lines.contains("a=x-nv-video[0].maxFPS:60"))
        XCTAssertTrue(lines.contains("a=x-nv-vqos[0].bitStreamFormat:1"))
        XCTAssertTrue(lines.contains("a=x-nv-video[0].bitDepth:8"))
        XCTAssertTrue(lines.contains("a=x-nv-video[0].chromaFormat:1"))
    }

    /// The picture comes to the bundle's socket only when the rig is asked to send it there.
    func testTheRigIsAskedForOneSocketOnlyWhenWanted() {
        for one in [true, false] {
            var options = NvstRtspSdp.AnnounceOptions(codec: .av1)
            options.officialCloudPath = true
            options.usesOneSocket = one
            let lines = NvstRtspSdp.buildAnnounceSdp(options).components(separatedBy: "\r\n")
            XCTAssertEqual(lines.filter { $0.hasPrefix("a=x-nv-general.enableUnifiedSocket:") },
                           ["a=x-nv-general.enableUnifiedSocket:\(one ? 1 : 0)"])
            XCTAssertTrue(lines.contains("a=x-nv-general.rtcVideoOnNativeBundle:0"))
        }
    }

    /// On one socket the picture and the sound are locked with the same key. A packet of the
    /// picture was once taken for sound, and no picture came.
    func testAPacketOfThePictureOnTheSoundsSocketGoesToThePicture() throws {
        let key = Data(repeating: 7, count: 32), salt = Data(repeating: 9, count: 12)
        let srtp = try NvstAudioSrtp(masterKey: key, masterSalt: salt, profile: .aeadAes256Gcm8)
        let pipeline = try NvstAudioReceivePipeline(srtp: srtp)
        let got = Packets()
        pipeline.onVideoPacket = { got.add($0) }

        // Version 2 with padding and an extension, type 101, then the picture's own block.
        let video = Data([0xb0, 101, 0, 1, 0, 0, 0, 0, 0, 0, 0, 5, 0x47, 0x53, 0, 4])
            + Data(repeating: 0, count: 16) + Data(repeating: 3, count: 40) + Data([0, 0, 3])
        let sound = Data([0x80, 63, 0, 1, 0, 0, 0, 0, 0, 0, 0, 6]) + Data(repeating: 1, count: 20)
        pipeline.ingest(try srtp.protect(video))
        pipeline.ingest(try srtp.protect(sound))
        pipeline.ingest(try srtp.protect(video))

        XCTAssertEqual(got.all, [video], "read once, with its padding")
        XCTAssertEqual(pipeline.snapshot.videoPackets, 1)
        XCTAssertEqual(pipeline.snapshot.authenticated, 1, "the sound is still counted as sound")
        XCTAssertEqual(pipeline.snapshot.replayDrops, 1)

        let receiver = try NvstVideoReceiver(handoff: NVSTVideoHandoff(
            clientUDPPort: 5000, videoPeerIP: "203.0.113.9", videoPeerPort: 5004, srtpProfile: .aeadAes256Gcm8,
            srtpAESKey: key, srtpSalt: salt, codec: .av1, rtpPayloadType: 96, rtpSSRC: 0, reorderWindowPackets: 32,
            maxAccessUnitBytes: 1 << 20, timeoutMilliseconds: 1000, pingVersion: nil, pingPayload: "PING",
            mjolnirUDPPort: nil, iceCredentials: nil))
        _ = receiver.process(opened: video)
        XCTAssertEqual(receiver.snapshot.authenticatedPackets, 1)
        guard case .dropped(.replayed)? = receiver.process(opened: video).first else { return XCTFail("taken twice") }
        XCTAssertEqual(receiver.snapshot.authenticatedPackets, 1)
    }

    /// A packet sent again can come thousands of packets later at a high bitrate.
    func testALatePacketIsStillTakenOnce() {
        var window = SrtpReplayWindow()
        XCTAssertTrue(window.accept(10_000))
        XCTAssertTrue(window.accept(6_000))
        XCTAssertFalse(window.accept(6_000))
        XCTAssertFalse(window.accept(5_000), "too old")
        XCTAssertTrue(window.accept(20_000))
        XCTAssertTrue(window.accept(16_000))
    }

    func testTheWayThatBroughtAPictureIsUsedFirst() {
        let key = "nativeWay", before = UserDefaults.standard.string(forKey: key)
        defer { UserDefaults.standard.set(before, forKey: key) }
        UserDefaults.standard.removeObject(forKey: key)
        XCTAssertEqual(NativeWay.preferred, .oneSocket)
        NativeWay.oneSocket.other.keep()
        XCTAssertEqual(NativeWay.preferred, .twoSockets)
        XCTAssertEqual(NativeWay.preferred.other, .oneSocket)
    }

    func testAutomaticAsksForAV1OnHardwareAndNeverAbove60() {
        XCTAssertEqual(Player.nativeCodec(.auto, fps: 60, av1Hardware: true), .av1)
        XCTAssertEqual(Player.nativeCodec(.auto, fps: 60, av1Hardware: false), .h265)
        XCTAssertEqual(Player.nativeCodec(.av1, fps: 60, av1Hardware: true), .av1)
        XCTAssertEqual(Player.nativeCodec(.hevc, fps: 120, av1Hardware: true), .h265)
        XCTAssertEqual(Player.nativeCodec(.h264, fps: 60, av1Hardware: true), .h264)
        XCTAssertEqual(Player.nativeCodec(.av1, fps: 120, av1Hardware: true), .h265)
        XCTAssertEqual(NativeStreamVideoCodec.h265.announced, "HEVC")
    }

    /// The rig is told the refresh the picture is really shown at: the stream's rate, which
    /// the HDMI output is matched to. 7a1adc8 told it 120 Hz on a 60 Hz output.
    func testTheRigIsToldTheRefreshTheStreamIsShownAt() {
        XCTAssertEqual(Player.displayRate(for: 60), 60)
        XCTAssertEqual(Player.displayRate(for: 120), 120)
        XCTAssertEqual(Player.displayRate(for: 120, displayMax: 60), 60)
    }

    /// The stats name the codec, not the decoder's format summary.
    func testStatsNameTheCodecAndItsFormat() {
        XCTAssertEqual(NativeEngine.codecName(.av1), "AV1")
        XCTAssertEqual(NativeEngine.codecName(.h265), "HEVC")
        XCTAssertEqual(NativeEngine.codecName(.h264), "H.264")
        XCTAssertEqual(NativeEngine.formatName("8BIT420"), "8-bit 4:2:0")
        XCTAssertEqual(NativeEngine.formatName("10BIT444"), "10-bit 4:4:4")
        XCTAssertEqual(NativeEngine.formatName("odd"), "odd")
    }

    func testLogLinesHideAddressesAndKeys() {
        XCTAssertEqual(NativeEngine.describe(["rtsps://203.0.113.9:322/nvst/abc"]), "rtsps:322 path")
        let line = NativeEngine.redact("connect 203.0.113.9 key=abcdef 0f8fad5b-d9cb-469f-a165-70867728950e")
        XCTAssertFalse(line.contains("203.0.113.9"))
        XCTAssertFalse(line.contains("abcdef"))
        XCTAssertFalse(line.contains("0f8fad5b"))
    }

    /// The host of a rig spells its address out, and the control session's id came through as
    /// "session=".
    func testLogLinesHideTheRigsNameAndSession() {
        let line = NativeEngine.redact("endpoint rtsps://203-0-113-9.rig.example.com:322/a failed (session=XNV12345, hmac=true) iceRemote=ab12")
        XCTAssertFalse(line.contains("203-0-113-9"))
        XCTAssertFalse(line.contains("example"))
        XCTAssertFalse(line.contains("XNV12345"))
        XCTAssertFalse(line.contains("ab12"))
        XCTAssertTrue(line.contains(":322/a failed"))
        XCTAssertTrue(line.contains("hmac=true"))
    }

    private let ms: UInt64 = 1_000_000

    func testAGapIsGivenTimeToSettle() {
        var t = NvstNackTracker()
        t.noteMissing(10...11, now: 100 * ms)
        XCTAssertTrue(t.takeDue(now: 102 * ms).isEmpty, "It may only be out of order")
        XCTAssertEqual(t.takeDue(now: 104 * ms), [10, 11])
        XCTAssertTrue(t.takeDue(now: 110 * ms).isEmpty)
        XCTAssertEqual(t.takeDue(now: 114 * ms), [10, 11], "A few are asked for again at once")
    }

    func testAGapBehindTheLastRepairPacketIsAskedForSooner() {
        var t = NvstNackTracker()
        t.noteMissing(10...10, now: 100 * ms)
        t.notePassed(12)
        XCTAssertTrue(t.takeDue(now: 100 * ms).isEmpty)
        XCTAssertEqual(t.takeDue(now: 101 * ms), [10])
    }

    func testANetworkThatSwapsPacketsIsGivenLonger() {
        var t = NvstNackTracker()
        t.noteMissing(5...5, now: 50 * ms)
        t.noteArrived(5, wasResent: true, now: 52 * ms)
        t.noteMissing(10...10, now: 100 * ms)
        t.notePassed(12)
        XCTAssertTrue(t.takeDue(now: 102 * ms).isEmpty)
        XCTAssertEqual(t.takeDue(now: 103 * ms), [10])
    }

    func testManyMissingPacketsWaitForTheirAnswer() {
        var t = NvstNackTracker()
        t.noteMissing(1...100, now: 100 * ms)
        XCTAssertEqual(t.takeDue(now: 104 * ms), Array(1...64), "One request holds no more")
        XCTAssertEqual(t.takeDue(now: 104 * ms), Array(65...100))
        XCTAssertTrue(t.takeDue(now: 120 * ms).isEmpty)
        XCTAssertEqual(t.takeDue(now: 140 * ms).count, 64)
    }

    func testAPacketIsGivenUpInTheEnd() {
        var t = NvstNackTracker()
        t.noteMissing(10...10, now: 100 * ms)
        XCTAssertTrue(t.isAwaiting(10, now: 150 * ms))
        XCTAssertFalse(t.isAwaiting(10, now: 100 * ms + NvstNackTracker.longestWaitNanoseconds))
        XCTAssertFalse(t.willAsk(now: 100 * ms + NvstNackTracker.longestWaitNanoseconds))
    }

    func testOneKeyframeRequestAnswersEverythingBrokenBeforeIt() {
        var t = NativeStreamKeyframeThrottle()
        XCTAssertEqual(t.ask(now: 10, keyframes: 1), .send)
        XCTAssertEqual(t.ask(now: 10.1, keyframes: 1), .no)
        XCTAssertEqual(t.ask(now: 10.3, keyframes: 1), .send)
    }

    /// A loss just after the keyframe came is a new one, so its request is put off, not dropped.
    func testALossAfterTheKeyframeIsAskedForLater() {
        var t = NativeStreamKeyframeThrottle()
        XCTAssertEqual(t.ask(now: 10, keyframes: 1), .send)
        guard case .wait(let seconds) = t.ask(now: 10.125, keyframes: 2) else { return XCTFail("not put off") }
        XCTAssertEqual(seconds, 0.125, accuracy: 0.001)
        XCTAssertEqual(t.ask(now: 10.2, keyframes: 2), .no, "one is already on its way")
        XCTAssertTrue(t.due(now: 10.25, keyframes: 2))
        XCTAssertEqual(t.ask(now: 10.3, keyframes: 2), .no)

        XCTAssertEqual(t.ask(now: 20, keyframes: 2), .send)
        XCTAssertNotEqual(t.ask(now: 20.1, keyframes: 3), .no)
        XCTAssertFalse(t.due(now: 20.25, keyframes: 4), "a keyframe came by itself")
    }

    /// A full list used to be emptied, and the session still running forgotten with it.
    func testTheSessionsRememberedLastAreKept() {
        var all = ["before": "web|1920|1080|60"]
        for i in 1...20 { all["s\(i)"] = "native|3840|2160|60|\(1000 + i)" }
        let kept = Player.newest(all)
        XCTAssertEqual(kept.count, 20)
        XCTAssertNil(kept["before"])
        XCTAssertNotNil(kept["s1"])
        XCTAssertEqual(Player.newest(kept, keep: 1), ["s20": "native|3840|2160|60|1020"])
    }
}

private final class Packets: @unchecked Sendable {
    private let lock = NSLock()
    private var list: [Data] = []
    func add(_ packet: Data) { lock.withLock { list.append(packet) } }
    var all: [Data] { lock.withLock { list } }
}
