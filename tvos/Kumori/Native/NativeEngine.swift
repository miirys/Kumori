import AVFoundation
import Foundation
import os
import UIKit

/// Streams one session over native NVST: the RTSPS control channel the rig advertises, its
/// SRTP video socket and the DTLS/SCTP bundle for control, audio and input. This is what the
/// official PC client does. A session asked for as the native client has to be streamed this
/// way: it never sends a WebRTC offer.
@MainActor
final class NativeEngine {
    var onProgress: (String) -> Void = { _ in }
    var onStats: (StreamStats) -> Void = { _ in }
    var onFailed: (String) -> Void = { _ in }
    /// The rig ended the stream itself, with what to say. `paused` when the session is still
    /// there to go back to.
    var onTerminated: (_ message: String, _ paused: Bool) -> Void = { _, _ in }
    /// Another device has the session now.
    var onTaken: () -> Void = {}
    /// The rig said how many seconds the session has left.
    var onTimeLeft: (Int) -> Void = { _ in }
    /// What the game does with the DLSS settings that were asked for.
    var onDlssState: (DlssState) -> Void = { _ in }
    /// The game's rumble for a player slot: heavy and light motor 0...1, held for seconds.
    var onRumble: (_ slot: Int, _ low: Double, _ high: Double, _ seconds: Double) -> Void = { _, _, _, _ in }
    /// The rig takes input now: what the controllers hold should be sent.
    var onInputReady: () -> Void = {}
    /// The rig gets nothing out of being asked by several ways, so it need not be asked again for a while.
    var onWaysUseless: () -> Void = {}
    private var ways: WaysOutcome?
    private var hasMoved = false
    private var pictureAt: Double?
    /// Whether the stream may have ended because the rig was asked by several ways.
    func mayMindWays(endedByRig: Bool = false) -> Bool {
        WaysBlame.falls(on: ways, moved: hasMoved, sincePicture: pictureAt.map { ProcessInfo.processInfo.systemUptime - $0 }, endedByRig: endedByRig)
    }
    /// What happened to controller input in this stream, as of the last sample.
    private(set) var input = InputStats()
    var trace: LaunchTrace?

    /// The handshake reached PLAY, so the rig is sending.
    private(set) var playing = false
    /// The rig answered, but not one packet of the picture has come. Worth asking it another way.
    var silent: Bool {
        guard packets == 0, let lastStage else { return false }
        return [.setup, .preparingVideo, .preparingBundle, .announce, .play].contains(lastStage)
    }
    private var packets: UInt64 = 0
    var way: NativeWay { options.way }
    /// The last handshake step reached, for the error screen and the log.
    private(set) var lastStage: NvstRtspStage?
    private(set) var codec: String?
    var muted = false { didSet { let m = muted; order { await $0.setAudioMuted(m) } } }

    private let options: NativeStreamOptions
    private let feed: PictureFeed
    private var stream: NativeStreamNVST?
    private var task: Task<Void, Never>?
    /// Input for the stream, carried out one at a time in the order it was made. A task for
    /// each report could overtake the one before it, and a button let go then stayed down.
    private typealias Order = @Sendable (NativeStreamNVST) async -> Void
    private var orders: AsyncStream<Order>.Continuation?
    private var carrier: Task<Void, Never>?
    private var closed = false
    private var lastSample: (at: Double, decoded: UInt64, bytes: UInt64, lost: UInt64, packets: UInt64)?
    private var lastLogged = Date.distantPast

    nonisolated private static let logger = Logger(subsystem: "app.kumori.tv", category: "native")

    init(options: NativeStreamOptions, feed: PictureFeed) {
        self.options = options
        self.feed = feed
        codec = options.codec.rawValue
    }

    /// The highest output channel count the audio route carries: 8, 6 or 2. An AV receiver
    /// on HDMI reports its own speaker layout here.
    static var audioChannels: Int {
        let carried = AVAudioSession.sharedInstance().maximumOutputNumberOfChannels
        let wanted = carried >= 8 ? 8 : (carried >= 6 ? 6 : 2)
        guard wanted > 2 else { return 2 }
        // Without a decoder for the surround layouts, stay stereo.
        let decodes = [NvstAudioLayout.surround51, .surround71].allSatisfy { (try? NvstOpusDecoder(layout: $0)) != nil }
        return decodes ? wanted : 2
    }

    func start() {
        let o = options
        let line = "native start \(o.width)x\(o.height)@\(o.fps) \(o.codec.rawValue) \(o.colorQuality) \(o.bitrateKbps) kbps audio \(o.audioChannelCount)ch \(o.way.rawValue) endpoints \(Self.describe(o.endpoints))"
        Self.logger.notice("\(line, privacy: .public)")
        let feed = feed
        let run = feed.startPacing()
        let stream = NativeStreamNVST(options: o,
            onFrame: { frame in feed.showPaced(frame.pixelBuffer, from: run) },
            onSample: { [weak self] sample in Task { @MainActor in self?.sampled(sample) } },
            onFailure: { [weak self] reason in Task { @MainActor in self?.failed(reason) } },
            onTermination: { [weak self] event in Task { @MainActor in self?.terminated(event) } },
            onProgress: { [weak self] stage in Task { @MainActor in self?.progressed(stage) } },
            onDiagnostic: { line in Self.logger.notice("nvst: \(Self.redact(line), privacy: .public)") },
            onRumble: { [weak self] events in Task { @MainActor in self?.rumbled(events) } },
            onInputReady: { [weak self] in Task { @MainActor in self?.inputReady() } },
            onTimeLeft: { [weak self] seconds in Task { @MainActor in self?.timeLeft(seconds) } },
            onDlssState: { [weak self] state in Task { @MainActor in self?.dlss(state) } },
            onWays: { [weak self] outcome in Task { @MainActor in self?.asked(outcome) } })
        self.stream = stream
        let (queue, orders) = AsyncStream.makeStream(of: Order.self)
        self.orders = orders
        carrier = Task.detached(priority: .userInitiated) {
            for await order in queue { await order(stream) }
        }
        task = Task { [weak self] in
            do {
                try await stream.start()
                await MainActor.run { self?.negotiated() }
            } catch {
                guard !Task.isCancelled else { return }
                let text = (error as? LocalizedError)?.errorDescription ?? String(describing: error)
                await MainActor.run { self?.failed(text) }
            }
        }
    }

    private func order(_ work: @escaping Order) { orders?.yield(work) }

    func sendGamepad(slot: Int, connected: Int, buttons: Int, lt: Int, rt: Int, lx: Int, ly: Int, rx: Int, ry: Int) {
        order { _ = await $0.sendGamepad(slot: slot, connected: connected, buttons: buttons, lt: lt, rt: rt, lx: lx, ly: ly, rx: rx, ry: ry) }
    }

    func sendMouse(dx: Int, dy: Int, wheel: Int, buttons: [(button: Int, pressed: Bool)]) {
        order { _ = await $0.sendMouse(dx: dx, dy: dy, wheel: wheel, buttons: buttons) }
    }

    /// Types keys on the rig, one after another, each pressed and let go.
    func sendKeys(_ keys: [KeyText.Key]) {
        guard let stream, !keys.isEmpty else { return }
        // After any keys still going out, so two batches can't interleave (letters out of
        // order, one batch's Shift landing on the other's keys).
        let before = typing
        typing = Task {
            await before?.value
            for k in keys {
                let mods = k.shift ? KeyText.shiftBit : 0
                if k.shift { await stream.sendKey(code: 0xA0, modifiers: 0, down: true) }
                await stream.sendKey(code: k.code, modifiers: mods, down: true)
                try? await Task.sleep(nanoseconds: 18_000_000)
                await stream.sendKey(code: k.code, modifiers: mods, down: false)
                if k.shift { await stream.sendKey(code: 0xA0, modifiers: 0, down: false) }
                try? await Task.sleep(nanoseconds: 14_000_000)
            }
        }
    }

    /// The keys being typed, for the next batch to wait on.
    private var typing: Task<Void, Never>?

    func requestKeyframe() {
        order { await $0.requestKeyframe() }
    }

    /// Stops the stream. The returned task finishes once the rig has been told (RTSPS
    /// TEARDOWN), so a reconnect can wait for it: a claim sent before the TEARDOWN lands
    /// would have its new seat torn down by it.
    @discardableResult
    func close() -> Task<Void, Never>? {
        guard !closed else { return nil }
        closed = true
        task?.cancel()
        feed.stopPacing()
        let stream = stream, starting = task, carrier = carrier
        self.stream = nil
        orders?.finish()
        orders = nil
        return Task {
            // The last reports let go of every button, and the game may play on without us.
            await carrier?.value
            await stream?.close()
            // Closed while still connecting, the handshake tells the rig itself as it stops.
            await starting?.value
        }
    }

    // MARK: Events

    private func progressed(_ stage: NvstRtspStage) {
        guard !closed else { return }
        lastStage = stage
        if stage == .play { playing = true }
        let line = "native stage \(stage.rawValue)"
        Self.logger.notice("\(line, privacy: .public)")
        if stage == .play { trace?.once(.nativePlay) } else { trace?.record(.nativeStep, TraceFields(n: Self.stageNumber(stage))) }
        onProgress(Self.step(stage))
    }

    private func asked(_ outcome: WaysOutcome) {
        guard !closed else { return }
        ways = outcome
        if outcome == .moved { hasMoved = true }
        if outcome == .kept || outcome == .silent { onWaysUseless() }
    }

    private func inputReady() {
        guard !closed else { return }
        Self.logger.notice("native input ready")
        onInputReady()
    }

    private func negotiated() {
        guard !closed else { return }
        playing = true
        let line = "native negotiated, waiting for video"
        Self.logger.notice("\(line, privacy: .public)")
        onProgress("Waiting for video")
    }

    private func sampled(_ s: NativeStreamNVSTSample) {
        guard !closed else { return }
        var stats = StreamStats()
        let parts = (s.resolution ?? "").split(separator: "x").compactMap { Int($0) }
        if parts.count == 2 { stats.width = parts[0]; stats.height = parts[1] }
        let now = Date()
        let at = s.sampledAt ?? ProcessInfo.processInfo.systemUptime
        if let last = lastSample, at - last.at > 0.2 {
            let dt = at - last.at
            stats.fps = Double(s.decoded &- last.decoded) / dt
            stats.bitrateMbps = Double(s.bytes &- last.bytes) * 8 / dt / 1_000_000
            // Loss over this sample, not since the stream began: a burst in the first seconds
            // otherwise kept the figure (and its colour) up for the rest of the session — the
            // f473521 run read 1.68, 0.44, 0.25 ... 0.07 % for one early burst.
            let lost = s.lost >= last.lost ? s.lost - last.lost : 0
            let got = s.packets >= last.packets ? s.packets - last.packets : 0
            stats.lossPct = got + lost > 0 ? Double(lost) / Double(got + lost) * 100 : nil
        }
        packets = s.packets
        if s.decoded > 0, pictureAt == nil { pictureAt = ProcessInfo.processInfo.systemUptime }
        lastSample = (at, s.decoded, s.bytes, s.lost, s.packets)
        input = s.input
        stats.rttMs = s.pingMilliseconds
        stats.decodeMs = s.decodeMilliseconds
        // The codec's name, not the decoder's format summary (7a1adc8 showed "8BIT420").
        stats.codec = Self.codecName(options.codec)
        stats.codecDetail = s.bitstream == "pending" ? nil : Self.formatName(s.bitstream)
        stats.hardwareDecode = s.hardware
        // Only what the decoder really made. Counting a received frame as one took the stream
        // live with a black screen, and switched off the fallback for one that never decodes.
        stats.framesDecoded = Int(clamping: s.decoded)
        stats.framesReceived = Int(clamping: s.received)
        stats.packetsReceived = Int(clamping: s.packets)
        stats.packetsLost = Int(clamping: s.lost)
        stats.packetsResent = s.resendRequests.map { Int(clamping: $0) }
        stats.packetsHeldUp = Int(clamping: s.heldUp ?? 0)
        stats.framesFailed = s.failed.map { Int(clamping: $0) }
        stats.jitterMs = s.jitterMilliseconds
        stats.transport = "Native (NVST)"
        stats.displayHz = UIScreen.main.maximumFramesPerSecond
        stats.audio = s.audioFormat
        if now.timeIntervalSince(lastLogged) >= 10 {
            lastLogged = now
            // Asked, decoded and shown are three different rates: the rig's encoder, this
            // decoder, and the HDMI mode the Apple TV is in (a 50 Hz mode shows at most 50).
            let hz = UIScreen.main.maximumFramesPerSecond
            // What reached the screen, next to the decoder's rate: the log only had the latter,
            // so a pacing drop could not be told from the rig sending fewer frames.
            let shown = feed.counters()
            let line = "native stats asked=\(self.options.width)x\(self.options.height)@\(self.options.fps) decoded=\(stats.width)x\(stats.height) fps=\(stats.fps.map { String(format: "%.1f", $0) } ?? "-") hdmiHz=\(hz) codec=\(stats.codec ?? "-") mbps=\(stats.bitrateMbps.map { String(format: "%.1f", $0) } ?? "-") loss=\(stats.lossPct.map { String(format: "%.2f", $0) } ?? "-") decodeMs=\(stats.decodeMs.map { String(format: "%.1f", $0) } ?? "-") rtt=\(stats.rttMs.map { String(format: "%.0f", $0) } ?? "-") resent=\(s.resendRequests ?? 0) failedFrames=\(s.failed ?? 0) shownTotal=\(shown.presented) droppedHere=\(shown.dropped) receivedFrames=\(s.received) decodedFrames=\(s.decoded) \(s.detail)"
            Self.logger.notice("\(line, privacy: .public)")
        }
        onStats(stats)
    }

    private func failed(_ reason: String) {
        guard !closed else { return }
        let at = lastStage?.rawValue ?? "before connecting"
        let line = "native failed at \(at): \(Self.redact(reason))"
        Self.logger.notice("\(line, privacy: .public)")
        onFailed(reason)
    }

    private var rumbleLogged = false

    private func rumbled(_ events: [NvstHapticEvent]) {
        guard !closed else { return }
        if !rumbleLogged {
            rumbleLogged = true
            Self.logger.notice("native rumble from the game, first: \(String(describing: events.first), privacy: .public)")
        }
        for e in events {
            onRumble(Int(e.gamepadIndex & 3), Double(e.leftMotor) / 65535, Double(e.rightMotor) / 65535,
                     Double(e.effectiveDurationMilliseconds) / 1000)
        }
    }

    private func terminated(_ event: NvstSeatTermination) {
        guard !closed else { return }
        let line = "native ended by the rig: \(String(describing: event))"
        Self.logger.notice("\(line, privacy: .public)")
        if event.isTakenOver {
            onTaken()
        } else if event.isSessionPause {
            onTerminated("The rig paused the stream. Your game is still open, so try again to go back to it.", true)
        } else {
            onTerminated("The rig ended the stream.", false)
        }
    }

    private func timeLeft(_ seconds: Int) {
        guard !closed else { return }
        Self.logger.notice("native session limit: \(seconds, privacy: .public) s left")
        onTimeLeft(seconds)
    }

    private func dlss(_ state: DlssState) {
        guard !closed else { return }
        Self.logger.notice("native DLSS, by the rig: \(String(describing: state), privacy: .public)")
        onDlssState(state)
    }

    // MARK: Words

    nonisolated static func codecName(_ c: NativeStreamVideoCodec) -> String {
        switch c {
        case .av1: return "AV1"
        case .h265: return "HEVC"
        case .h264: return "H.264"
        }
    }

    /// "8BIT420" as "8-bit 4:2:0".
    nonisolated static func formatName(_ summary: String) -> String {
        let u = summary.uppercased()
        let depth = u.hasPrefix("10") ? "10-bit" : (u.hasPrefix("8") ? "8-bit" : nil)
        let chroma = u.hasSuffix("444") ? "4:4:4" : (u.hasSuffix("422") ? "4:2:2" : (u.hasSuffix("420") ? "4:2:0" : nil))
        guard let depth, let chroma else { return summary }
        return "\(depth) \(chroma)"
    }

    private nonisolated static func step(_ stage: NvstRtspStage) -> String {
        switch stage {
        case .connecting: return "Connecting to the rig"
        case .upgrading, .options: return "Opening the stream"
        case .describe, .setup: return "Setting up the stream"
        case .preparingVideo, .preparingBundle: return "Preparing video and sound"
        case .announce: return "Starting the picture"
        case .play: return "Starting the picture"
        }
    }

    private nonisolated static func stageNumber(_ stage: NvstRtspStage) -> Int {
        [NvstRtspStage.connecting, .upgrading, .options, .describe, .setup, .preparingVideo, .preparingBundle, .announce, .play]
            .firstIndex(of: stage) ?? -1
    }

    /// Endpoints for the log: scheme and port only, never the host.
    nonisolated static func describe(_ endpoints: [String]) -> String {
        endpoints.map { e in
            guard let u = URLComponents(string: e) else { return "?" }
            return "\(u.scheme ?? "?"):\(u.port.map(String.init) ?? "-")\(u.path.isEmpty ? "" : " path")"
        }.joined(separator: ", ")
    }

    /// Strips keys, passwords and session ids from a diagnostic line.
    nonisolated static func redact(_ line: String) -> String {
        var out = line
        for secret in secrets {
            out = secret.stringByReplacingMatches(in: out, range: NSRange(out.startIndex..., in: out), withTemplate: "[redacted]")
        }
        return out
    }

    /// Made once: the handshake alone puts hundreds of lines through here.
    private nonisolated static let secrets: [NSRegularExpression] = [
        #"(?i)(key|pwd|password|ufrag|fingerprint|sessionid|session|iceremote)[=:]\s*[^\s,)]+"#,
        // A rig's host name spells out its address with dashes.
        #"(?<=://)[^\s/:]+"#,
        #"[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}"#,
        #"\b\d{1,3}([.-]\d{1,3}){3}\b"#,
    ].compactMap { try? NSRegularExpression(pattern: $0) }
}
