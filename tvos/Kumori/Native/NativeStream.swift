import CoreMedia
import CoreVideo
import Foundation
import os

// The native NVST receiver's session driver. Adapted for Kumori from OpenNOW's
// NativeStreamNVST.swift (github.com/Lacrowx/OpenNOW at 445865e, ios/OpenNOWiOS/OpenNOWiOS,
// MIT, Copyright (c) 2025 Zortos). The protocol modules it drives are in Kumori/NVST, with their
// own licenses and upstream record. Changes from the original: it takes Kumori's session and
// options instead of OpenNOW's store types, sends Kumori's controller state directly, and drops
// the iOS-only paths (touch, HID and DualSense passthrough, microphone).

/// A decoded frame for the renderer.
struct NativeStreamNVSTFrame: @unchecked Sendable {
    let pixelBuffer: CVPixelBuffer
    let time: CMTime
}

/// The video codecs the native receiver can ask the rig for.
enum NativeStreamVideoCodec: String, CaseIterable, Sendable {
    case h264 = "H264"
    case h265 = "H265"
    case av1 = "AV1"

    /// The codec name the RTSP negotiation announces.
    var announced: String { self == .h265 ? "HEVC" : rawValue }
}

/// Pixel-surface checks the VideoToolbox decoder makes on 10-bit output. From OpenNOW's
/// NativeStreamHDRMetal.swift; the Metal renderer itself is not used here.
enum NativeStreamTenBitSurface {
    static func chroma(_ format: OSType) -> String? {
        switch format {
        case kCVPixelFormatType_420YpCbCr10BiPlanarFullRange, kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange: return "4:2:0"
        case kCVPixelFormatType_422YpCbCr10BiPlanarFullRange, kCVPixelFormatType_422YpCbCr10BiPlanarVideoRange: return "4:2:2"
        case kCVPixelFormatType_444YpCbCr10BiPlanarFullRange, kCVPixelFormatType_444YpCbCr10BiPlanarVideoRange: return "4:4:4"
        default: return nil
        }
    }

    static func preserves444(_ buffer: CVPixelBuffer) -> Bool {
        chroma(CVPixelBufferGetPixelFormatType(buffer)) == "4:4:4"
            && CVPixelBufferGetPlaneCount(buffer) == 2
            && CVPixelBufferGetWidthOfPlane(buffer, 0) == CVPixelBufferGetWidthOfPlane(buffer, 1)
            && CVPixelBufferGetHeightOfPlane(buffer, 0) == CVPixelBufferGetHeightOfPlane(buffer, 1)
    }
}

struct NativeStreamVideoLiveness {
    enum Action: Equatable { case none, requestKeyframe, failed }
    /// How long without a picture is the end of the stream, in seconds.
    var patience: UInt64 = 20
    private var lastProgressAt: UInt64
    private var lastDecoded: UInt64 = 0
    private var lastRequestAt: UInt64?

    init(now: UInt64) { lastProgressAt = now }

    mutating func observe(decoded: UInt64, now: UInt64) -> Action {
        if decoded > lastDecoded {
            lastDecoded = decoded
            lastProgressAt = now
            lastRequestAt = nil
            return .none
        }
        let age = now >= lastProgressAt ? now - lastProgressAt : 0
        if age >= patience * 1_000_000_000 { return .failed }
        guard age >= 1_000_000_000 else { return .none }
        if let lastRequestAt, now >= lastRequestAt, now - lastRequestAt < 1_000_000_000 { return .none }
        lastRequestAt = now
        return .requestKeyframe
    }
}

/// A PLI on an unopened feedback channel can be discarded without an error. The
/// host also accepts an explicit IDR command on its reliable control channel.
enum NativeStreamKeyframeRecovery {
    @discardableResult
    static func request(sendControl: (NvstControlCommand) -> Bool, sendUDP: () -> Void) -> Bool {
        let sent = sendControl(.idrRequest())
        if !sent { sendUDP() }
        return sent
    }
}

/// How often the rig may be asked for a keyframe. One request in the window answers everything
/// broken before its keyframe arrives, so the rest are dropped. A loss after that keyframe is a
/// new one: dropping its request left the picture broken until something else asked.
struct NativeStreamKeyframeThrottle {
    enum Answer: Equatable { case send, wait(Double), no }
    static let window = 0.25
    private var lastAt: Double?
    private var keyframesAtLast: UInt64 = 0
    /// The keyframe count when the request put off was made.
    private var waitingSince: UInt64?

    mutating func ask(now: Double, keyframes: UInt64) -> Answer {
        if let lastAt, now >= lastAt, now - lastAt < Self.window {
            guard waitingSince == nil, keyframes > keyframesAtLast else { return .no }
            waitingSince = keyframes
            return .wait(Self.window - (now - lastAt))
        }
        lastAt = now
        keyframesAtLast = keyframes
        waitingSince = nil
        return .send
    }

    /// The wait is over. Whether the request is still wanted: not when a keyframe came meanwhile.
    mutating func due(now: Double, keyframes: UInt64) -> Bool {
        defer { waitingSince = nil }
        guard let waitingSince, keyframes == waitingSince else { return false }
        lastAt = now
        keyframesAtLast = keyframes
        return true
    }
}

/// One second of the running native stream, for the stats overlay and the log.
struct NativeStreamNVSTSample: Sendable {
    let received: UInt64
    let decoded: UInt64
    let bytes: UInt64
    let lost: UInt64
    let packets: UInt64
    let resolution: String?
    let decodeMilliseconds: Double
    let pingMilliseconds: Double?
    let jitterMilliseconds: Double
    let hardware: Bool
    let pixelFormat: String
    let bitstream: String
    let detail: String
    var audioFormat: String?
    /// Packets the receiver asked the rig to resend, and frames the decoder failed on.
    var resendRequests: UInt64?
    var failed: UInt64?
    /// Packets that came only once they were asked for again. A picture waited for each.
    var heldUp: UInt64?
    /// When the counters above were read (`systemUptime`). Rates are worked out against this,
    /// not against when the sample reached the main actor, which wanders with its load.
    var sampledAt: Double?
    /// What happened to controller input so far.
    var input = InputStats()
}

/// How the rig is asked to send the picture. When one way brings none, the other is tried on the
/// same rig, and the way that worked is used first the next time.
///
/// On 26 December 2026 a real rig sent nothing to a socket of its own, and played with one socket
/// (from the PC app). The logs from November have the Apple TV playing with two.
enum NativeWay: String, Sendable {
    /// Everything on the bundle's socket. The packets of the picture are locked with the sound's key.
    case oneSocket
    /// The picture on a socket of its own, locked with the key from ANNOUNCE.
    case twoSockets

    var other: NativeWay { self == .oneSocket ? .twoSockets : .oneSocket }

    /// How long PLAY may have been answered without a single packet of the picture. A rig that
    /// means to send does so at once.
    var patience: Double { self == .oneSocket ? 4 : 8 }

    private static let key = "nativeWay"
    static var preferred: NativeWay { UserDefaults.standard.string(forKey: key).flatMap(NativeWay.init(rawValue:)) ?? .oneSocket }
    func keep() { UserDefaults.standard.set(rawValue, forKey: Self.key) }
}

/// What one native stream is set up with. Nothing here is a secret except `sessionID`, which
/// never goes to the log.
struct NativeStreamOptions: Sendable {
    var sessionID: String
    /// The rig's advertised RTSPS control endpoints, exactly as it gave them.
    var endpoints: [String]
    var width: Int
    var height: Int
    var fps: Int
    var codec: NativeStreamVideoCodec
    var bitrateKbps: Int
    /// "8bit_420", "10bit_420", "8bit_444" or "10bit_444".
    var colorQuality: String = "8bit_420"
    var hdr = false
    /// 2, 6 or 8.
    var audioChannelCount = 2
    /// The refresh rate the display runs at, for frame pacing.
    var displayFPS = 60
    var muted = false
    var way = NativeWay.oneSocket
    /// The rig is to time several ways before the game starts, and the stream takes the best (`WayChoice`).
    var findsWay = false
    /// The rig marks what the game draws on top of its picture and encodes that finer.
    var finerHud = false

    var resolution: String { "\(width)x\(height)" }
}

actor NativeStreamNVST {
    private let options: NativeStreamOptions
    private let onFrame: @Sendable (NativeStreamNVSTFrame) -> Void
    private let onSample: @Sendable (NativeStreamNVSTSample) -> Void
    private let onFailure: @Sendable (String) -> Void
    private let onTermination: @Sendable (NvstSeatTermination) -> Void
    private let onProgress: @Sendable (NvstRtspStage) -> Void
    private let onDiagnostic: (@Sendable (String) -> Void)?
    private let onRumble: (@Sendable ([NvstHapticEvent]) -> Void)?
    private let onInputReady: (@Sendable () -> Void)?
    private let onTimeLeft: (@Sendable (Int) -> Void)?
    private let onDlssState: (@Sendable (DlssState) -> Void)?
    private let onWays: (@Sendable (WaysOutcome) -> Void)?
    /// Asked for several ways already, whatever came of it. Once is enough.
    private var askedWays = false
    private var movedAt: Double?
    /// The round trip by the rig's own count, once it has said one.
    private var rigRoundTrip: Double?
    private let clock = NvstSessionClock()
    private var reserver: NvstLocalBundleReserver?
    private var rtsp: NvstRtspSession?
    private var receiver: NvstMjolnirReceiver?
    private var bundle: NvstNativeBundle?
    private var decoder: NvstVideoToolboxDecoder?
    private var pipeline: NvstVideoPipeline?
    private let feedback = NvstFeedbackSender()
    private var stopped = false
    /// The rig being told the stream is over, which a second `close()` waits for too.
    private var ending: Task<Void, Never>?
    private var bundleGeneration: UInt64 = 0
    private var preparationError: Error?
    private var sampling: Task<Void, Never>?
    private var keepalive: Task<Void, Never>?
    private var qos: Task<Void, Never>?
    private var inputSequence: UInt16 = 0
    private var gamepadSequences: [UInt16: UInt16] = [:]
    private var padLane = PadLane()
    private var registeredBitmap: UInt16 = NvstGamepadPacket.connectedBitmap
    private var activatedInput = false
    private var inputStats = InputStats()
    private var qosSequence: UInt32 = 0
    private var lastQosBytes: UInt64 = 0
    private var lastDelay: UInt32 = 0
    private var lastRtpStatsFrame: UInt64 = 0
    private var lastControlStatsAt: Date?
    private var keyframeThrottle = NativeStreamKeyframeThrottle()
    private var keyframeRequests = 0
    private var controlKeyframeRequests = 0
    private var udpKeyframeRequests = 0
    private var videoLiveness = NativeStreamVideoLiveness(now: DispatchTime.now().uptimeNanoseconds)
    private var didFinish = false
    /// When PLAY was answered (`systemUptime`).
    private var playedAt: Double?
    private var oneSocket: Bool { options.way == .oneSocket }
    /// Asked for one socket, the rig hears nothing on the control channel before PLAY, as from
    /// NVIDIA's own app and the PC app.
    private var mayTalk: Bool { !oneSocket || playedAt != nil }
    private var videoPorts = "none"
    private var muted: Bool

    init(options: NativeStreamOptions,
         onFrame: @escaping @Sendable (NativeStreamNVSTFrame) -> Void,
         onSample: @escaping @Sendable (NativeStreamNVSTSample) -> Void,
         onFailure: @escaping @Sendable (String) -> Void,
         onTermination: @escaping @Sendable (NvstSeatTermination) -> Void,
         onProgress: @escaping @Sendable (NvstRtspStage) -> Void,
         onDiagnostic: (@Sendable (String) -> Void)? = nil,
         onRumble: (@Sendable ([NvstHapticEvent]) -> Void)? = nil,
         onInputReady: (@Sendable () -> Void)? = nil,
         onTimeLeft: (@Sendable (Int) -> Void)? = nil,
         onDlssState: (@Sendable (DlssState) -> Void)? = nil,
         onWays: (@Sendable (WaysOutcome) -> Void)? = nil) {
        self.options = options
        self.muted = options.muted
        self.onFrame = onFrame; self.onSample = onSample; self.onFailure = onFailure
        self.onTermination = onTermination
        self.onProgress = onProgress
        self.onDiagnostic = onDiagnostic
        self.onRumble = onRumble
        self.onInputReady = onInputReady
        self.onTimeLeft = onTimeLeft
        self.onDlssState = onDlssState
        self.onWays = onWays
    }

    func start() async throws {
        guard !stopped else { throw CancellationError() }
        guard !options.endpoints.isEmpty else { throw NvstRtspNegotiationError.missingEndpoint }
        clock.start()
        let reserver = NvstLocalBundleReserver(bundleProvider: { [weak self] handoff, micOffered, seatAudioLayouts in
            await self?.prepareBundle(handoff: handoff, microphoneOffered: micOffered, seatAudioLayouts: seatAudioLayouts)
        })
        self.reserver = reserver
        // The rig's DESCRIBE can offer a 720p60 baseline even for a larger allocation, so the
        // mode is always announced explicitly: viewport, frame rate, codec, depth and chroma.
        let input = NvstRtspNegotiationInput(sessionID: options.sessionID, rtspsEndpoints: options.endpoints,
            resolution: options.resolution, fps: options.fps, codec: options.codec.announced,
            // Initial is the mode's target; the ceiling sits well above it. The official client
            // announces initial 25 Mbps against a 100 Mbps maximum, and VQOS's bandwidth estimator
            // needs that gap to hold the target under the normal trickle of loss. Pinning the two
            // equal (as this once did) left no headroom: one 0.1% loss burst throttled a 50 Mbps
            // 4K60 request down to ~29 Mbps with nothing to recover toward. The ceiling is at least
            // the official client's 100 Mbps, and never below twice the target.
            bitrateKbps: options.bitrateKbps,
            maximumBitrateKbps: max(100_000, options.bitrateKbps * 2),
            colorQuality: options.colorQuality, hdrEnabled: options.hdr, audioChannelCount: options.audioChannelCount,
            rtcpOnSctp: true, disablesOwdCongestionControl: false, vsyncMode: .adaptive,
            // The PC app played on one socket with chroma format 0 for the ordinary 4:2:0.
            announceOverrides: [("x-nv-vqos[0].dfc.enable", "0")]
                + (options.finerHud ? [("x-nv-video[0].captureSettings.captureStrategy", "13"), ("x-nv-vqos[0].qpDelta.enabled", "1")] : [])
                + (oneSocket && options.colorQuality.hasSuffix("420") ? [("x-nv-video[0].chromaFormat", "0")] : []),
            usesOneSocket: oneSocket)
        do {
            let negotiated = try await NvstRtspNegotiator(reserver: reserver, logger: onDiagnostic, onProgress: onProgress).negotiate(input,
                onVideoReady: { [weak self] handoff in
                    guard let self else { throw CancellationError() }
                    try await self.startVideo(handoff)
                }, onAnnounceReady: { [weak self] _ in try await self?.punchBeforePlay() })
            if stopped || didFinish || Task.isCancelled {
                await negotiated.release("cancelled")
                throw CancellationError()
            }
            rtsp = negotiated
            if let preparationError { throw preparationError }
            playedAt = ProcessInfo.processInfo.systemUptime
            bundle?.played()
            // The channel can have opened before the answer to PLAY.
            if bundle?.isControlChannelOpen == true { controlOpened() }
            videoLiveness = NativeStreamVideoLiveness(now: DispatchTime.now().uptimeNanoseconds)
            if movedAt != nil { videoLiveness.patience = 8 }
            sampling = Task { [weak self] in
                while !Task.isCancelled {
                    await self?.sample()
                    do { try await Task.sleep(nanoseconds: 1_000_000_000) } catch { return }
                }
            }
        } catch {
            await close()
            throw error
        }
    }

    private func prepareBundle(handoff: NVSTVideoHandoff, microphoneOffered: Bool,
                               seatAudioLayouts: [NvstAudioLayout]) async -> NvstBundleReservation? {
        guard !stopped else { return nil }
        do {
            let nativeBundle = NvstNativeBundle(handoff: handoff, identity: try NvstDtlsIdentity(), logger: nil)
            bundle = nativeBundle
            let generation = bundleGeneration
            feedback.configure(channelWriter: { [weak nativeBundle] data in _ = nativeBundle?.sendFeedback(data) },
                               senderSSRC: NvstVideoReceiver.clientSSRC, mediaSSRC: 0)
            nativeBundle.onControlChannelOpen = { [weak self] in Task { await self?.ifCurrent(generation) { $0.controlOpened() } } }
            nativeBundle.onPartiallyReliableControlOpen = { [weak self] in Task { await self?.ifCurrent(generation) { $0.qosOpened() } } }
            nativeBundle.onFeedbackChannelOpen = { [weak self] in Task { await self?.ifCurrent(generation) { $0.feedbackOpened() } } }
            nativeBundle.onInputProtocolNegotiated = { [weak self] _ in Task { await self?.ifCurrent(generation) { $0.activateInput() } } }
            nativeBundle.onWayGivenUp = { [onWays, onDiagnostic] in
                onDiagnostic?("ways: back to the first one, the pictures didn't come by the other")
                onWays?(.kept)
            }
            nativeBundle.onSeatTermination = { [weak self] event in
                Task { await self?.ifCurrent(generation) { $0.terminate(event) } }
            }
            nativeBundle.onFailure = { [weak self] reason in Task { await self?.ifCurrent(generation) { $0.fail(reason) } } }
            nativeBundle.onAudioDiagnostic = { [onDiagnostic] message in onDiagnostic?("audio: \(message)") }
            // The game's rumble. Haptics are switched on with input (activateInput).
            nativeBundle.onHapticEvents = onRumble
            if oneSocket { nativeBundle.onVideoPacket = { [weak receiver] packet in receiver?.take(opened: packet) } }
            nativeBundle.onSeatStats = { [weak self] stats in
                let trip = Double(stats.roundTripDelayMilliseconds)
                guard trip > 0, trip <= 5000 else { return }
                Task { await self?.ifCurrent(generation) { $0.rigRoundTrip = trip } }
            }
            nativeBundle.onCustomMessage = { [onDlssState] payload in
                if let state = DlssState(message: payload) { onDlssState?(state) }
            }
            nativeBundle.onSessionLimitUpdate = { [onTimeLeft] update in onTimeLeft?(update.remainingSeconds) }
            // Kumori sends no microphone.
            let identity = try await nativeBundle.prepare(microphone: nil, audioChannelCount: options.audioChannelCount,
                                                          seatAudioLayouts: seatAudioLayouts,
                                                          videoSocket: oneSocket ? reserver?.takeBundleSocket() : nil)
            guard !stopped else { nativeBundle.close(); return nil }
            nativeBundle.setRemoteAudioMuted(muted)
            pipeline?.attach(bundle: nativeBundle)
            return NvstBundleReservation(bundlePort: identity.bundlePort, mjolnirPort: handoff.mjolnirUDPPort ?? handoff.clientUDPPort,
                localAddress: identity.localAddress, iceCredentials: reserver?.localIceCredentials,
                dtlsFingerprint: identity.dtlsFingerprint, microphoneNegotiated: nativeBundle.microphoneNegotiation.negotiated,
                microphoneSenderSsrc: nativeBundle.microphoneNegotiation.senderSsrc)
        } catch { preparationError = error; return nil }
    }

    private func startVideo(_ handoff: NVSTVideoHandoff) throws {
        guard !stopped else { throw CancellationError() }
        if let preparationError { throw preparationError }
        // Video must be armed before ANNOUNCE. The bundle identity is prepared during ANNOUNCE,
        // then attached to this pipeline before PLAY begins.
        bundleGeneration &+= 1
        receiver?.stop(); pipeline?.stop(); decoder?.invalidate()
        bundle?.close(); bundle = nil
        keepalive?.cancel(); keepalive = nil; qos?.cancel(); qos = nil
        feedback.stop(); activatedInput = false
        playedAt = nil
        preparationError = nil; rigRoundTrip = nil; lastQosBytes = 0; lastDelay = 0; qosSequence = 0
        keyframeThrottle = NativeStreamKeyframeThrottle()
        keyframeRequests = 0; controlKeyframeRequests = 0; udpKeyframeRequests = 0
        lastRtpStatsFrame = 0; lastControlStatsAt = nil; gamepadSequences.removeAll()

        let decoder = NvstVideoToolboxDecoder(codec: handoff.codec, requiresTenBit444: options.colorQuality == "10bit_444")
        self.decoder = decoder
        if let onDiagnostic { decoder.onDecodeFailure = { _, message in onDiagnostic(message) } }
        let callback = onFrame
        decoder.onPixelBuffer = { pixelBuffer, time, _ in
            callback(NativeStreamNVSTFrame(pixelBuffer: pixelBuffer, time: time))
        }
        let pipeline = NvstVideoPipeline(decoder: decoder, clock: clock,
            frameTimeMicroseconds: UInt32(1_000_000 / max(1, options.fps)),
            displayVsyncMicroseconds: UInt32(1_000_000 / max(1, options.displayFPS)),
            logger: onDiagnostic, mediaSink: nil,
            onKeyframeNeeded: { [weak self] in Task { await self?.requestKeyframe() } },
            onFatalDecodeError: { [weak self] reason in
                Task { await self?.fail(reason) }
            })
        self.pipeline = pipeline
        pipeline.attach(bundle: bundle)
        let descriptor = oneSocket ? -1 : reserver?.takeMjolnirDescriptor() ?? -1
        let receiver = try NvstMjolnirReceiver(handoff: handoff, sendsReceiverReports: false, existingDescriptor: descriptor)
        self.receiver = receiver
        videoPorts = oneSocket ? "the bundle's, to \(handoff.videoPeerPort)"
            : "\(handoff.mjolnirUDPPort ?? handoff.clientUDPPort) to \(handoff.videoPeerPort)"
        receiver.onAccessUnit = { unit in pipeline.submit(unit) }
        receiver.onRecoveryNeeded = { [weak self] _ in Task { await self?.requestKeyframe() } }
        receiver.onRetransmissionWanted = { sequences in pipeline.requestRetransmission(of: sequences) }
        receiver.onDiagnostic = onDiagnostic
        feedback.setReportProvider { [weak receiver] in receiver?.receiverReportBlock() }
        if !oneSocket { try receiver.start() }
    }

    private func punchBeforePlay() async throws {
        if !oneSocket { receiver?.beginHolePunch() }
        try? await Task.sleep(nanoseconds: 60_000_000)
        if options.findsWay, oneSocket, !askedWays { try await findWay() }
    }

    /// The way back from the rig can't be seen from here, so the rig times a few. It takes 0.1 to 0.3 s,
    /// and a rig whose channels aren't open in time is told to play without.
    private func findWay() async throws {
        for _ in 0..<40 where bundle?.isControlChannelOpen == false && !stopped {
            try? await Task.sleep(nanoseconds: 10_000_000)
        }
        guard !stopped, let bundle, bundle.isControlChannelOpen else { return }
        askedWays = true
        onWays?(.asking)
        guard let found = await bundle.findWay() else { return }
        onDiagnostic?(found.line)
        onWays?(found.outcome)
        if found.outcome == .moved { movedAt = ProcessInfo.processInfo.systemUptime }
        if found.outcome == .silent { throw NvstNativeBundle.BundleError.associationUnavailable }
    }

    private func ifCurrent(_ generation: UInt64, _ action: @Sendable (isolated NativeStreamNVST) -> Void) {
        guard !stopped, generation == bundleGeneration else { return }
        action(self)
    }

    private func controlOpened() {
        guard !stopped, mayTalk, keepalive == nil else { return }
        _ = bundle?.sendControl(.windowStateChange())
        _ = bundle?.sendControl(.systemStateChange())
        // A stream on one socket starts with a whole picture by itself.
        if !oneSocket { requestKeyframe() }
        // The input version can arrive before this channel is open, and input waits for both.
        activateInput()
        keepalive = Task { [weak self] in
            while !Task.isCancelled {
                await self?.sendKeepalive()
                do { try await Task.sleep(nanoseconds: 3_000_000_000) } catch { return }
            }
        }
    }

    private func sendKeepalive() {
        guard !stopped else { return }
        _ = bundle?.sendControl(.pingBackAck(streamValue: UInt32(truncatingIfNeeded: receiver?.feedbackCounters.framesEmitted ?? 0)))
    }

    private func feedbackOpened() {
        guard !stopped else { return }
        if let ssrc = receiver?.stats.boundSSRC { feedback.updateMediaSSRC(ssrc) }
        feedback.start()
    }

    private func qosOpened() {
        guard !stopped, qos == nil else { return }
        qos = Task { [weak self] in
            while !Task.isCancelled {
                await self?.sendQos()
                do { try await Task.sleep(nanoseconds: UInt64(NvstQosReport.interval * 1_000_000_000)) } catch { return }
            }
        }
    }

    private func sendQos() {
        guard !stopped, mayTalk, let bundle, let receiver else { return }
        let counters = receiver.feedbackCounters
        let stats = receiver.stats
        qosSequence &+= 1
        let delay = UInt32(clamping: Int(Double(stats.lastJitter) * 1_000_000 / 90_000))
        let delta = counters.bytesReceived >= lastQosBytes ? counters.bytesReceived - lastQosBytes : 0
        let report = NvstQosReport(sequence: qosSequence, framesReceived: UInt32(truncatingIfNeeded: counters.framesEmitted),
            bytesReceived: UInt32(truncatingIfNeeded: counters.bytesReceived),
            // The flat capability figure the official client sends on every report, whatever rate
            // it is actually getting. This field is a capability class, not a measurement:
            // reporting our observed or target throughput here closes the rate-control loop at
            // whatever we are currently given and throttles the stream (215-297 fps/30s against the
            // official client's 412-503). Overriding it to the target bitrate was starving 4K60.
            linkCapabilityKbps: NvstQosReport.defaultLinkCapabilityKbps,
            rtpTimestamp: counters.lastRtpTimestamp, previousBytesReceived: UInt32(truncatingIfNeeded: lastQosBytes),
            delayMicroseconds: delay, delayTrendMicroseconds: delay > lastDelay ? delay - lastDelay : lastDelay - delay,
            intervalBits: UInt32(clamping: delta * 8), isWarmedUp: clock.elapsedMicroseconds() >= 1_900_000)
        _ = bundle.sendPartiallyReliableControl(report.command)
        lastQosBytes = counters.bytesReceived; lastDelay = delay
        if stats.framesEmitted >= lastRtpStatsFrame + NvstRtpStatsReport.frameInterval {
            lastRtpStatsFrame = stats.framesEmitted
            let frame = UInt32(truncatingIfNeeded: stats.framesEmitted)
            let report = NvstRtpStatsReport(frameNumber: frame, totalReceivedPackets: stats.authenticatedPackets,
                outOfOrderPackets: UInt32(clamping: stats.outOfOrderPackets), dropEvents: UInt32(clamping: stats.recoveries),
                latePackets: UInt32(clamping: stats.latePackets), droppedPackets: UInt32(clamping: stats.droppedPackets),
                recoveredPackets: UInt32(clamping: stats.recoveredPackets), maxDropBurstLength: stats.maxLossBurst,
                maxWaitingQueueDepth: stats.maxReorderDepth, duplicatePackets: UInt32(clamping: stats.duplicatePackets),
                micChatSentDataBytes: bundle.microphoneSentBytes)
            _ = bundle.sendPartiallyReliableControl(report.command)
            _ = bundle.sendPartiallyReliableControl(NvstRtpNackStatsReport(frameNumber: frame,
                nackRequestsSent: UInt32(clamping: stats.nack.requestsSent),
                nackedPacketsRequested: UInt32(clamping: stats.nack.packetsRequested),
                nackedPacketsReceived: UInt32(clamping: stats.nack.packetsReceived),
                nackedPacketsUtilized: UInt32(clamping: stats.nack.packetsReceived),
                nackedPacketsRetried: UInt32(clamping: stats.nack.packetsRetried)).command)
        }
        if lastControlStatsAt.map({ Date().timeIntervalSince($0) >= NvstControlChannelStatsReport.transmitInterval }) ?? true {
            let stats = bundle.controlChannelStats
            _ = bundle.sendPartiallyReliableControl(NvstControlChannelStatsReport(timestampMicroseconds: clock.elapsedMicroseconds(),
                totalMessagesSent: stats.totalSent, totalMessagesFailed: stats.totalFailed, totalBytesSent: stats.totalBytes,
                commands: stats.commands).command)
            lastControlStatsAt = Date()
        }
    }

    private func activateInput() {
        guard !stopped, mayTalk, !activatedInput, let bundle, bundle.isInputReady else { return }
        activatedInput = true
        _ = bundle.sendControl(NvstInputActivation.enableInput(counter: 1, isEnabled: false))
        _ = bundle.sendControl(NvstInputActivation.deviceDescriptor(timestampMicroseconds: clock.elapsedMicroseconds(), connectedBitmap: registeredBitmap))
        _ = bundle.sendControl(NvstInputActivation.mouseCursorCapture(isEnabled: true))
        _ = bundle.sendControl(NvstInputActivation.mimicRemoteCursor(isEnabled: true))
        _ = bundle.sendControl(.windowStateChange()); _ = bundle.sendControl(.systemStateChange())
        _ = bundle.sendControl(NvstInputActivation.enableInput(counter: UInt32(clamping: (pipeline?.snapshot.frameAcksSent ?? 0) + 1)))
        let haptics = NvstRemoteInput.framed(NvstRemoteInput.hapticsState(enabled: true),
            framing: .enveloped, sequence: inputSequence, timestampMicroseconds: clock.elapsedMicroseconds())
        _ = bundle.sendControl(NvstControlCommand(code: .remoteInput, payload: haptics))
        // The announcement only allows for it. Zero is the strength it is meant to have.
        if options.finerHud {
            _ = bundle.sendCustom(NvstControlCommand(code: .customMessage, payload: Data(#"{"messageType":"SCXDeltaQpMap","dataType":"application/json","sizeInBytes":8,"messageRecipient":"NvStreamer","data":"value:0;"}"#.utf8)))
        }
        inputStats.version = bundle.inputProtocolVersion.map(Int.init)
        onInputReady?()
    }

    /// One controller's state, as Kumori's pads report it: XInput buttons, triggers 0...255,
    /// sticks -32768...32767 with up positive. `connected` is the mask of every pad slot in use.
    @discardableResult
    func sendGamepad(slot: Int, connected: Int, buttons: Int, lt: Int, rt: Int, lx: Int, ly: Int, rx: Int, ry: Int) -> Bool {
        guard !stopped else { return false }
        guard activatedInput, let bundle else {
            inputStats.record(.drop(.notReady))
            return false
        }
        let mask = UInt16(truncatingIfNeeded: connected & 0x0f)
        let bitmap = mask | (mask << 8)
        if bitmap != registeredBitmap {
            // A pad that left is first let go under the bitmap that still lists it, as the
            // WebRTC route does (PadWire). Sent after the new descriptor, its neutral state
            // names a pad the seat no longer has and can be ignored, leaving a stick held.
            let before = registeredBitmap
            let gone = (before & 0x0f) & ~mask
            for s in 0..<4 where gone & UInt16(1 << s) != 0 {
                let index = UInt16(s)
                let seq = (gamepadSequences[index] ?? 0) &+ 1
                let release = NvstGamepadPacket(sequence: seq, timestampMicroseconds: clock.elapsedMicroseconds(),
                                                buttons: 0, gamepadIndex: index, connectedBitmap: before)
                if let data = try? release.command.encoded { _ = bundle.sendInput(data) }
                // The count goes on from here, never back to 1: a pad that came back was
                // numbered below the seat's last report and ignored as late until the stream
                // was restarted.
                gamepadSequences[index] = seq
            }
            registeredBitmap = bitmap
            _ = bundle.sendControl(NvstInputActivation.deviceDescriptor(timestampMicroseconds: clock.elapsedMicroseconds(), connectedBitmap: registeredBitmap))
        }
        // A pad that left has been let go above. Another report for it would name a pad the
        // seat was just told is gone.
        guard mask & UInt16(1 << (slot & 3)) != 0 else { return true }
        let index = UInt16(slot & 3)
        let seq = (gamepadSequences[index] ?? 0) &+ 1
        gamepadSequences[index] = seq
        let pad = NvstGamepadPacket(sequence: seq, timestampMicroseconds: clock.elapsedMicroseconds(),
            buttons: UInt16(truncatingIfNeeded: buttons),
            leftTrigger: UInt8(clamping: lt), rightTrigger: UInt8(clamping: rt),
            leftStickX: Int16(clamping: lx), leftStickY: Int16(clamping: ly),
            rightStickX: Int16(clamping: rx), rightStickY: Int16(clamping: ry),
            gamepadIndex: index, connectedBitmap: bitmap)
        let inTurn = padLane.keepsTurn(slot: Int(index), buttons: buttons, lt: lt, rt: rt, now: DispatchTime.now().uptimeNanoseconds / 1000)
        let sent = (try? pad.command.encoded).map { bundle.sendInput($0, inTurn: inTurn) } ?? false
        inputStats.record(.partial, accepted: sent)
        return sent
    }

    /// Relative mouse input, as Kumori's mouse mode reports it: a move, a wheel step (in
    /// Windows wheel units) and button changes, 1 left, 2 middle, 3 right. The same remote
    /// input packets OpenNOW's native client sends (NativeStreamNVSTInput, types 7 to 10).
    @discardableResult
    func sendMouse(dx: Int, dy: Int, wheel: Int, buttons: [(button: Int, pressed: Bool)]) -> Bool {
        guard !stopped, activatedInput, let bundle else { return false }
        var packets: [Data] = []
        var sent = true
        if dx != 0 || dy != 0 {
            let move = NvstRemoteInput.mouseMove(deltaX: Int16(clamping: dx), deltaY: Int16(clamping: dy))
            // Movement that waits for a lost packet before it comes to the game as a jerk. One that
            // comes with a click stays in line with it, so the click lands where it was made.
            if buttons.isEmpty {
                sent = bundle.sendMovement(remoteInput(move))
            } else {
                packets.append(move)
            }
        }
        if wheel != 0 { packets.append(NvstRemoteInput.mouseWheel(delta: Int16(clamping: wheel))) }
        for b in buttons {
            guard let button = NvstRemoteInput.Button(rawValue: UInt8(truncatingIfNeeded: b.button)) else { continue }
            packets.append(NvstRemoteInput.mouseButton(button, isPressed: b.pressed))
        }
        for packet in packets { sent = bundle.sendControl(remoteInput(packet)) && sent }
        return sent
    }

    private func remoteInput(_ packet: Data) -> NvstControlCommand {
        inputSequence &+= 1
        return NvstControlCommand(code: .remoteInput, payload: NvstRemoteInput.framed(packet, framing: .enveloped, sequence: inputSequence,
                                                                                      timestampMicroseconds: clock.elapsedMicroseconds()))
    }

    /// One key going down or up: Windows virtual-key code and modifier bits (shift 0x01).
    @discardableResult
    func sendKey(code: UInt16, modifiers: UInt16, down: Bool) -> Bool {
        guard !stopped, activatedInput, let bundle else { return false }
        return bundle.sendControl(remoteInput(NvstRemoteInput.keyboard(virtualKey: code, modifiers: modifiers, isPressed: down)))
    }

    func requestKeyframe() {
        guard !stopped else { return }
        switch keyframeThrottle.ask(now: ProcessInfo.processInfo.systemUptime, keyframes: keyframesSoFar) {
        case .send: sendKeyframeRequest()
        case .no: break
        case .wait(let seconds):
            let generation = bundleGeneration
            Task { [weak self] in
                try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
                await self?.ifCurrent(generation) { $0.sendLateKeyframeRequest() }
            }
        }
    }

    private var keyframesSoFar: UInt64 { receiver?.stats.keyframesEmitted ?? 0 }

    private func sendLateKeyframeRequest() {
        guard keyframeThrottle.due(now: ProcessInfo.processInfo.systemUptime, keyframes: keyframesSoFar) else { return }
        sendKeyframeRequest()
    }

    private func sendKeyframeRequest() {
        keyframeRequests += 1
        let controlSent = NativeStreamKeyframeRecovery.request(
            sendControl: { bundle?.sendControl($0) ?? false },
            sendUDP: { receiver?.requestKeyframe() })
        if controlSent { controlKeyframeRequests += 1 }
        else { udpKeyframeRequests += 1 }
        if bundle?.isFeedbackChannelOpen == true {
            if let ssrc = receiver?.stats.boundSSRC { feedback.updateMediaSSRC(ssrc) }
            try? feedback.sendKeyframeRequestNow()
            feedback.requestKeyframe()
        }
    }

    private func sample() async {
        guard !stopped, let receiver, let decoder, let pipeline else { return }
        let stats = receiver.stats
        if let ssrc = stats.boundSSRC { feedback.updateMediaSSRC(ssrc) }
        let sampledAt = ProcessInfo.processInfo.systemUptime
        let decoded = decoder.decodedFrameCount
        if stats.authenticatedPackets == 0, let playedAt, sampledAt - playedAt >= options.way.patience {
            fail("No packet of the picture arrived.")
            return
        }
        if let movedAt, sampledAt - movedAt > WaysBlame.breaks { videoLiveness.patience = 20 }
        switch videoLiveness.observe(decoded: decoded, now: DispatchTime.now().uptimeNanoseconds) {
        case .none: break
        case .requestKeyframe: if !oneSocket || stats.authenticatedPackets > 0 { requestKeyframe() }
        case .failed:
            fail(bundle?.isControlChannelOpen == true
                ? "Video stopped arriving from the rig."
                : "The rig\u{2019}s control channel didn\u{2019}t connect.")
            return
        }
        let counters = receiver.feedbackCounters
        var ping = receiver.roundTripMilliseconds
        if ping < 0, let rigRoundTrip { ping = rigRoundTrip }
        if ping < 0, let rtsp { ping = await rtsp.controlRoundTripMilliseconds() }
        if oneSocket { receiver.updateRoundTrip(milliseconds: ping) }
        guard !stopped else { return }
        let state = pipeline.snapshot
        let detail = "hardware=\(decoder.isHardwareAccelerated) resolution=\(decoder.decodedResolution ?? "pending") output=\(decoder.outputPixelFormatName) bitstream=\(decoder.bitstreamFormat?.summary ?? "pending") failed=\(decoder.failedFrameCount) keyframeRequests=\(keyframeRequests) keyframes=\(stats.keyframesEmitted) fec=\(stats.recoveredPackets) nack=\(stats.nack.requestsSent) auth=\(stats.authenticatedPackets)"
        var nvstSample = NativeStreamNVSTSample(received: counters.framesEmitted, decoded: decoded, bytes: counters.bytesReceived,
            lost: stats.finalizedLossPackets, packets: stats.authenticatedPackets, resolution: decoder.decodedResolution,
            decodeMilliseconds: state.decodeP50Milliseconds, pingMilliseconds: rigRoundTrip ?? (ping >= 0 ? ping : nil),
            jitterMilliseconds: Double(stats.lastJitter) / 90, hardware: decoder.isHardwareAccelerated,
            pixelFormat: decoder.outputPixelFormatName, bitstream: decoder.bitstreamFormat?.summary ?? "pending", detail: detail)
        nvstSample.audioFormat = bundle?.audioFormatLabel
        nvstSample.resendRequests = UInt64(stats.nack.requestsSent)
        nvstSample.heldUp = stats.nack.packetsReceived
        nvstSample.failed = UInt64(decoder.failedFrameCount)
        nvstSample.sampledAt = sampledAt
        nvstSample.input = inputStats
        onSample(nvstSample)
    }

    private func fail(_ reason: String) {
        guard !stopped, !didFinish else { return }
        didFinish = true
        onFailure(reason)
        Task { await self.close() }
    }

    private func terminate(_ event: NvstSeatTermination) {
        guard !stopped, !didFinish else { return }
        didFinish = true
        onTermination(event)
        Task { await self.close() }
    }

    func setAudioMuted(_ muted: Bool) {
        self.muted = muted
        bundle?.setRemoteAudioMuted(muted)
    }

    /// What reached each socket, for every try. A stream without a picture can then
    /// be told apart from the log alone: nothing arrived, it couldn't be read, or it wasn't decoded.
    private func noteArrivals() {
        guard let onDiagnostic else { return }
        let socket = receiver?.inbound ?? NvstInboundCounters()
        let read = receiver?.stats
        let decoded = decoder?.decodedFrameCount ?? 0
        let control = bundle?.isControlChannelOpen ?? false
        let audio = bundle?.audioFormatLabel ?? "none"
        onDiagnostic("try over: \(options.codec.rawValue) \(options.resolution)@\(options.fps), \(options.way.rawValue), video port \(videoPorts)")
        onDiagnostic("try over: video socket in=\(socket.total) rtp=\(socket.rtp) stunOk=\(socket.stunSuccessResponses) stunErr=\(socket.stunErrorResponses) punches=\(socket.punchesSent), video on the bundle's=\(bundle?.videoPackets ?? 0)")
        onDiagnostic("try over: packets read=\(read?.authenticatedPackets ?? 0) frames=\(read?.framesEmitted ?? 0) decoded=\(decoded), bundle control=\(control) audio=\(audio)")
    }

    /// Ends the stream and returns once the rig has been told. Also when a failure began the
    /// ending already: the next claim has to wait for that one just the same.
    func close() async {
        if let ending { await ending.value; return }
        guard !stopped else { return }
        stopped = true
        noteArrivals()
        bundleGeneration &+= 1
        sampling?.cancel(); sampling = nil
        keepalive?.cancel(); keepalive = nil
        qos?.cancel(); qos = nil
        feedback.stop()
        receiver?.stop(); receiver = nil
        pipeline?.stop(); pipeline?.attach(bundle: nil); pipeline = nil
        bundle?.close(); bundle = nil
        // Hardware teardown can wait for output callbacks; keep it off the main actor.
        decoder?.invalidate(); decoder = nil
        reserver?.release(); reserver = nil
        let session = rtsp; rtsp = nil
        guard let session else { return }
        let ending = Task { await session.release("Kumori native transport closed") }
        self.ending = ending
        await ending.value
    }
}
