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
