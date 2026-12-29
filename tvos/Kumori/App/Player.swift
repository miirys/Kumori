import Combine
import Foundation
import LiveKitWebRTC
import UIKit
import OSLog
import SwiftUI

/// Starts a game, follows it through the queue, runs the stream and ends it.
@MainActor
final class Player: ObservableObject {
    enum Phase: Equatable {
        case starting(String)
        case queued(Int)
        case connecting(String)
        case live
        case ended(String, error: Bool)
    }

    @Published private(set) var phase: Phase?
    @Published private(set) var game: Game?
    @Published private(set) var stats = StreamStats()
    @Published private(set) var video: LKRTCVideoTrack?
    @Published private(set) var session: CloudSession?
    /// What happened to controller input in the running stream.
    @Published private(set) var inputStats = InputStats()
    /// The previous stream's last numbers, kept for Settings › Debug after it ends.
    @Published private(set) var lastStats: StreamStats?
    @Published private(set) var lastInput: InputStats?
    @Published var notice: String?
    @Published var menuOpen = false {
        didSet {
            pads.paused = menuOpen
            if !menuOpen { menuClosedAt = Date(); framed = false; showsStats = false; filters.bare = false }
            touched()
        }
    }
    /// The picture stands back beside the menu, seen whole while what lies over it is changed.
    @Published var framed = false
    /// The menu is on its Stats page, so they show beside it.
    @Published var showsStats = false
    /// A shoulder button in the menu: the page before (-1) or after (1).
    let pageTurns = PassthroughSubject<Int, Never>()
    /// What is done to the picture on its way to the screen.
    let filters: PictureFilters
    /// The bitrate this stream was set up with, 0 for Automatic.
    @Published private(set) var bitrate = 0
    /// Set while the stream has stayed below its target for a few seconds, with why.
    @Published private(set) var belowTarget: BelowTargetReason?
    /// Seconds until the idle timer ends the session, while its warning is up.
    @Published private(set) var idleLeft: Double?
    /// What the running game takes of the DLSS settings, a line each.
    @Published private(set) var dlss: [DlssLine] = []
    /// What this launch asked for. Nothing for a session picked up from elsewhere, which keeps
    /// what it was started with.
    private var dlssAsked = DlssOverrides()
    private var dlssState: DlssState?
    /// The game is another device's now. Only while the end of the stream is on screen.
    @Published private(set) var takenOver = false
    /// How many packets had come at the last look, and when that last went up.
    private var packetsAt: (count: Int, at: Double) = (0, 0)
    private var askingWhoPlays = false
    private var health = FrameHealth()
    private var way = RouteHealth()
    private var waySaid = false
    /// When a controller was last used, on the system's uptime clock.
    private var touchedAt: Double = 0
    private var idle: IdleClock?
    private var idleTicker: Timer?
    private var tally = StreamTally()
    private var lastTallyAt: Double?
    private var feedSample: (at: Double, presented: UInt64)?
    private var lowNoticeShown = false
    private var warnedLeft = Set<Int>()
    /// The current stream has been written to the history.
    private var recorded = false
    private var liveStartedAt: Date?
    private var menuClosedAt = Date.distantPast
    @Published var muted = false { didSet { engine?.muted = muted; native?.muted = muted } }

    private let app: AppModel
    private let settings: Settings
    private let pads = Gamepads()
    private var engine: StreamEngine?
    /// The native receiver, for a session asked for as the native client.
    private var native: NativeEngine?
    /// The last native stream's teardown, still on its way to the rig.
    private var nativeClosing: Task<Void, Never>?
    /// When that teardown was done, on the system's uptime clock.
    private var nativeClosedAt: Double?
    /// The on-screen video view's feed. The stream view hands it over; the native receiver
    /// draws into it directly, as a WebRTC track does.
    weak var screen: PictureFeed?
    /// The output channel count the native session was asked for.
    private var nativeAudio = 2
    /// Set when a native 4K stream failed before its picture: the next native ask in this
    /// launch goes no higher than this, so 1440p is tried before the TV client's 1080p.
    private var nativeMaxHeight: Int?
    /// How the rig is asked for the picture in this launch, when not in the way that worked last.
    private var nativeWay: NativeWay?
    /// Set once the first way brought no picture: what this launch was before the rig in hand was
    /// asked the other way, for the fallback if that brings none either.
    private var otherWayFrom: (resumed: ActiveSession?, fresh: Bool)?
    private var cloud: Cloudmatch?
    private var job: Task<Void, Never>?
    private var watchdog: Task<Void, Never>?
    private var lastResume: ActiveSession?
    private var liveSince: Date?
    /// When this game's first picture came up. A reconnect or a mode change keeps it, so
    /// "Playing for" in the menu doesn't start again from zero.
    private var playingSince: Date?
    /// The way and mode a picture last came up with in this launch. A reconnect that fails
    /// says nothing against a way that has worked.
    private var lastLive: (route: Route, mode: (width: Int, height: Int, fps: Int))?
    /// A session the server said is over, though its list may still hold it for a moment.
    private var goneId: String?
    /// When the rig said this session ends, once it has.
    private var sessionEndsAt: Date?
    /// Since when the session in hand has had its rig.
    private var sessionSince: Date?
    /// The mark the last "Your session ends in" notice was for.
    private var endMark: Int?

    /// What the current (or last) launch did, step by step. Kept after it ends for About and
    /// the error screen.
    @Published private(set) var trace: LaunchTrace?
    /// Set by "Try 1080p at 60 fps": this launch asks for the mode every membership and route
    /// accepts, with the codec every Apple TV decodes. Settings are left as they are.
    @Published private(set) var safeAttempt = false
    /// Video frames handed to the on-screen renderer in this attempt.
    private var framesShown = 0

    // How the session in hand was asked for, and whether it can still be swapped for another.
    private var route = Route.web
    private var routeFresh = false
    private var skipped = Set<Route>()
    private var askedHeight = 0
    private var pendingNote: String?
    private var sizeChecks = 0
    /// The size and rate last asked of the server, for when its answer doesn't say.
    private var asked: (width: Int, height: Int, fps: Int)?
    /// The frame rate the running stream was set up for.
    private var streamFps = 60
    /// A codec used instead of the chosen one for this game only, after AV1 failed at a high rate.
    private var codecOverride: CodecChoice?
    private static let log = Logger(subsystem: "app.kumori.tv", category: "player")
    private var warnedHot = false
    /// True when the session in hand was claimed, so its listing may still show the old mode.
    private var claimed = false
    /// A stream from this launch has been on screen. A session that has shown a picture is
    /// never ended for being silent.
    private var everLive = false
    /// The silent session picked up in this launch was already given back once.
    private var restartedSilent = false
    /// The sessions the account already had when this fresh launch began. Backing out while
    /// the rig is being asked for ends any new one for the game that isn't among them.
    private var launchKnown = Set<String>()

    init(app: AppModel, settings: Settings) {
        self.app = app
        self.settings = settings
        filters = PictureFilters(settings: settings)
        pads.onMenu = { [weak self] in
            // The same press that closes the menu also arrives here, so wait a beat before reopening.
            guard let self, self.phase == .live, Date().timeIntervalSince(self.menuClosedAt) > 0.4 else { return }
            self.menuOpen = true
        }
        KumoriLink.shared.gameOwnsInput = { [weak self] in
            guard let self else { return false }
            // The game's from the first picture on, even a moment before it counts as live: on
            // 7a1adc8 the controller kept moving the screens behind the stream. Until there is a
            // picture the waiting screen is up, and its Cancel has to answer this controller too.
            let streaming: Bool
            switch self.phase {
            case .live: streaming = true
            case .connecting: streaming = self.framesShown > 0
            default: streaming = false
            }
            return streaming && !self.menuOpen
        }
        pads.onChange = { [weak self] text in
            guard let self, self.phase == .live else { return }
            self.notice = text
        }
        pads.onActivity = { [weak self] in self?.touched() }
        pads.onTurn = { [weak self] by in
            guard let self, self.menuOpen else { return }
            self.pageTurns.send(by)
        }
        // The game's rumble for a controller relayed by Kumori Link goes back to the box.
        pads.rumbleRemote = { slot, low, high, ms in KumoriLink.shared.rumble(slot: slot, low: low, high: high, milliseconds: ms) }
    }

    // MARK: Session safety

    /// Play time left on the membership, counted down while this stream plays.
    var timeLeft: TimeLeft? {
        guard let m = app.membership else { return nil }
        return TimeLeft.estimate(reportedHours: m.hoursLeft, unlimited: m.unlimited, at: app.membershipAt, liveSince: liveSince, now: Date())
    }

    /// How much of the rig's own limit on this session is left, while a stream is up.
    var sessionSpan: SessionSpan? {
        guard liveSince != nil else { return nil }
        return SessionSpan.of(tier: app.membership?.tier, since: sessionSince, ends: sessionEndsAt)
    }

    /// The card in the rig, by the name players know it by.
    var rig: String? { (session?.gpu ?? sampleGpu).map(RigName.of).flatMap { $0.isEmpty ? nil : $0 } }
    /// Only fixtures have one.
    private var sampleGpu: String?

    /// Where the way to a picture is, for the waiting screen's bar.
    var waitStep: WaitProgress.Step {
        switch phase {
        case .queued(let place): return .queued(place)
        case .connecting: return .connecting
        case .starting where session?.ready == false: return .setup(session?.setupMs.map { Double($0) / 1000 })
        default: return .asking
        }
    }

    /// Seconds until the idle timer would end the session, or nil when it's off or no
    /// stream is playing.
    var idleSecondsLeft: Double? { idle?.left(at: ProcessInfo.processInfo.systemUptime) }

    /// Someone used a controller or Kumori's menu: the idle timer starts again.
    func touched() {
        touchedAt = ProcessInfo.processInfo.systemUptime
        idle?.touched(at: touchedAt)
        if idleLeft != nil { idleLeft = nil }
    }

    private func startSafetyTimer() {
        idle = settings.idleMinutes > 0 ? IdleClock(minutes: settings.idleMinutes, now: ProcessInfo.processInfo.systemUptime) : nil
        idleLeft = nil
        idleTicker?.invalidate()
        idleTicker = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.safetyTick() }
        }
    }

    private func stopSafetyTimer() {
        idleTicker?.invalidate()
        idleTicker = nil
        idle = nil
        idleLeft = nil
    }

    private func safetyTick() {
        guard phase == .live else { return }
        let now = ProcessInfo.processInfo.systemUptime
        if let idle {
            if idle.expired(at: now) {
                endIdle()
                return
            }
            let warn = idle.warning(at: now)
            // Assigned only when it changes: every assignment redraws what watches the player.
            let left = warn ? idle.left(at: now) : nil
            if idleLeft != left { idleLeft = left }
        }
        // The membership's time: say so once at an hour left, and again at 15 minutes.
        if let left = timeLeft, !left.unlimited {
            for mark in [60, 15] where left.seconds <= Double(mark * 60) && !warnedLeft.contains(mark) {
                // Every mark already passed counts as said, so a stream that starts with ten
                // minutes left gets one notice, not the hour's and then the quarter's a second later.
                warnedLeft.formUnion([60, 15].filter { left.seconds <= Double($0 * 60) })
                if left.seconds > 0 {
                    notice = "\(left.label) of playtime left this month"
                }
                break
            }
        }
    }

    /// Nobody touched a controller for the chosen time: end the session in the cloud, so a
    /// forgotten game doesn't use up the membership's hours, and say why.
    private func endIdle() {
        // The time the running clock was started with, which is what actually ran out.
        let minutes = idle.map { Int($0.limit / 60) } ?? settings.idleMinutes
        trace?.record(.left, TraceFields(note: "idle timer"))
        recordStream(endedBy: "idle", message: nil)
        let s = session
        let cm = cloud
        let resumed = lastResume
        stopEngine()
        job?.cancel()
        menuOpen = false
        if let s, let cm {
            var bases = [s.controlBase]
            if let r = resumed { bases += Cloudmatch.bases(r) }
            bases += places().map(\.url)
            endForSure(s.id, cm, bases)
        } else if let r = resumed {
            quit(r)
        }
        session = nil
        lastResume = nil
        phase = .ended("No input for \(IdleClock.label(minutes))", error: false)
    }

    /// Writes the stream that just stopped to the history, once.
    private func recordStream(endedBy: String, message: String?) {
        guard let started = liveStartedAt, !recorded else { return }
        recorded = true
        let s = stats
        let now = Date()
        StreamHistory.shared.add(StreamRecord(
            gameId: game?.id, title: game?.title, startedAt: started, endedAt: now,
            seconds: Int(now.timeIntervalSince(started)), targetFps: streamFps,
            width: s.width > 0 ? s.width : nil, height: s.height > 0 ? s.height : nil,
            codec: s.codec, transport: s.transport,
            averageFps: tally.averageFps.map { ($0 * 10).rounded() / 10 }, minimumFps: tally.fpsMin.map { $0.rounded() },
            framesShown: s.framesShown, framesDropped: s.framesDroppedHere,
            averageRttMs: tally.averageRtt.map { $0.rounded() }, averageMbps: tally.averageMbps.map { ($0 * 10).rounded() / 10 },
            // The whole session's loss where the counts are known: the overlay's figure is
            // the last second's (native), which would make the history read one moment.
            lossPct: s.packetsLost.flatMap { lost in s.packetsReceived + lost > 0 ? Double(lost) / Double(s.packetsReceived + lost) * 100 : nil } ?? s.lossPct,
            lowSeconds: Int(tally.lowSeconds), endedBy: endedBy, message: message
        ))
    }

    var active: Bool { phase != nil }

    /// A session is still held on the server after the stream stopped, so it can be ended
    /// from the error screen instead of left running.
    var holdsSession: Bool { session != nil || lastResume != nil }

    /// What is really on screen, as a mode. Nil until a stream is connecting.
    var playing: StreamMode? {
        guard let phase, !isEnded(phase) else { return nil }
        // A claimed session's listing can still show the mode it had before, so there the
        // mode just asked for counts; once a stream is set up, the rate it was set up for.
        let listed = claimed ? asked?.height ?? session?.height : session?.height
        guard let h = stats.height > 0 ? stats.height : listed else { return nil }
        let fps = engine != nil || native != nil ? streamFps : (claimed ? asked?.fps : nil) ?? session?.fps ?? 60
        return StreamMode.closest(height: h, fps: fps)
    }

    var playingFor: TimeInterval? { liveSince.map { Date().timeIntervalSince(playingSince ?? $0) } }

    private func isEnded(_ p: Phase) -> Bool {
        if case .ended = p { return true }
        return false
    }

    // MARK: Starting

    /// Play or Resume on the browsing screens. Ignored while a stream is up or on its way:
    /// a press that reached a screen underneath the stream (a remote press, a spammed button)
    /// tore the running stream down to start it over, and the new one hung.
    func launch(_ g: Game?, session: ActiveSession?) {
        var stale = false
        if let phase {
            // A launch whose screen never came up ends here with no screen to close it: that
            // one may be replaced. Anything else means a stream is up or on its way.
            guard isEnded(phase), !StreamPresenter.isShowing else {
                Self.log.notice("ignored Play/Resume from the browsing screens while a stream is up")
                return
            }
            stale = true
            finish()
        }
        if let session { resume(session, game: g) } else if let g { play(g) }
        // The phase went from ended to starting without passing through nothing, so the
        // screen that watches it never saw a change: put the stream screen up here.
        if stale {
            DispatchQueue.main.async { [self] in
                if active, !StreamPresenter.isShowing { StreamPresenter.show(player: self, settings: settings, app: app) }
            }
        }
    }

    /// Starts `g`, or picks up its session if one is already running for the account.
    func play(_ g: Game) {
        if let running = app.session(for: g), running.sessionId != goneId {
            resume(running, game: g)
        } else {
            startFresh(g)
        }
    }

    /// The ways to ask for this mode. GeForce NOW decides how large a stream may be from the
    /// kind of client that asks. As the TV client it gave 1920 × 1080 at 60 fps to every 4K
    /// ask, at 60 and at 120 fps (build 9de1d9d, Debug page). Asked as the PC client over
    /// WebRTC, the rig never sent an offer (444ce95): a session asked for as the native client
    /// is streamed natively, over RTSPS and SRTP. So a mode above 1080p60 is asked for as the
    /// native client and played by the native receiver, the way the PC app and OpenNOW's tvOS
    /// client do it. If that fails, the TV client's 1080p60 is the fallback.
    private func routes(_ t: (width: Int, height: Int, fps: Int)) -> [Route] {
        guard NativeRequest.wanted(width: t.width, height: t.height, fps: t.fps) else { return [.web] }
        // Every launch tries the native client first. A failure is only remembered for this
        // launch: remembering it for a day (as before) sent every game for that day to the TV
        // client's 1080p after one failed start, which read as 4K and 1440p "stopping working".
        return [Route.native].filter { !skipped.contains($0) }
    }

    /// Whether the native client may be asked right now.
    private var nativeAllowed: Bool {
        return !skipped.contains(.native)
    }

    /// The most the TV client has been given: 1080p at 60 fps.
    private func tvCap(_ t: (width: Int, height: Int, fps: Int)) -> (width: Int, height: Int, fps: Int) {
        Route.needsDesktop(width: t.width, height: t.height, fps: t.fps) ? (min(t.width, 1920), min(t.height, 1080), min(t.fps, 60)) : t
    }

    /// The mode to ask for: the one chosen in Settings, or the closest one the membership includes.
    private func target() -> (width: Int, height: Int, fps: Int) {
        if safeAttempt { return (1920, 1080, 60) }
        let m = settings.mode
        let fps = min(m.fps, Capabilities.maxFps)
        guard let mem = app.membership, mem.tier?.caseInsensitiveCompare("Ultimate") != .orderedSame, !mem.modes.isEmpty else { return (m.width, m.height, fps) }
        // A TV is 16:9. The list can also hold 16:10 and ultrawide modes, which would letterbox.
        let wide = mem.modes.filter { $0.width * 9 == $0.height * 16 }
        let modes = wide.isEmpty ? mem.modes : wide
        if modes.contains(where: { $0.height >= m.height && $0.fps >= fps }) { return (m.width, m.height, fps) }
        guard let best = modes.filter({ $0.height <= m.height && $0.fps <= fps }).max(by: { ($0.height, $0.fps) < ($1.height, $1.fps) }) else {
            return (m.width, m.height, fps)
        }
        notice = "Your \(mem.tier.map { "\($0) " } ?? "")membership goes up to \(name(best.height, best.fps))"
        return (best.width, best.height, best.fps)
    }

    private func name(_ height: Int, _ fps: Int) -> String { "\(lines(height)) at \(fps) fps" }
    private func lines(_ height: Int) -> String { height >= 2160 ? "4K" : "\(height)p" }

    /// Where to ask for a rig: the chosen location, or wherever the account is served from.
    private func places() -> [(name: String?, url: String)] {
        if let r = app.regions.first(where: { $0.name == settings.region }) { return [(r.name, r.url)] }
        return [(nil, app.streamingBase)]
    }

    /// Starts a fresh record for a launch the player asked for. Retries inside one launch
    /// (a 4K route falling back, a reconnect) keep adding to the same record.
    private func newTrace() {
        trace = LaunchTrace()
        safeAttempt = false
        trace?.record(.select)
    }

    /// Called by the stream screen once it is up, or when it couldn't be shown.
    func presented(_ ok: Bool) {
        trace?.record(ok ? .presented : .presentFailed)
        if !ok, phase != nil {
            // Without a screen there is nothing to stream to, whichever way it is asked for.
            job?.cancel()
            end("Kumori couldn\u{2019}t open the player. Try again.", error: true, fallback: false)
        }
    }

    /// Called from the renderer, off the main thread, when the first frame of a track reaches
    /// the on-screen video view.
    nonisolated func frameShown() {
        Task { @MainActor in
            guard self.engine != nil || self.native != nil else { return }
            self.framesShown += 1
            guard self.framesShown == 1 else { return }
            self.trace?.once(.firstFrame)
            self.goLive()
        }
    }

    /// `step` is what the waiting screen says until `obtain` has something of its own to say.
    /// `again` for a reconnect to the rig in hand.
    private func begin(_ g: Game?, step: String, again: Bool = false, _ obtain: @escaping @MainActor (Cloudmatch) async throws -> CloudSession) {
        recordStream(endedBy: "switched", message: nil)
        stopEngine(again: again)
        job?.cancel()
        // A launch from the browsing screens starts a new record; a retry, reconnect or
        // fallback inside the player keeps adding to the one in hand.
        if trace == nil || phase == nil { newTrace() }
        // Said at once: the last stream's teardown may be waited for first. With nothing on
        // screen for those seconds, Play and Resume looked dead right after leaving a game.
        phase = .starting(step)
        framesShown = 0
        takenOver = false
        packetsAt = (0, 0)
        game = g
        stats = StreamStats()
        dlssState = nil
        dlss = []
        menuOpen = false
        notice = nil
        sizeChecks = 0
        liveSince = nil
        let cm = Cloudmatch { [app] force in try await app.serviceToken(force: force) }
        cloud = cm
        job = Task {
            do {
                try await settleNative()
                try Task.checkCancellation()
                let s = try await obtain(cm)
                if Task.isCancelled { return }
                session = s
                noteDlss()
                sessionSince = Self.since(s.id, fresh: lastResume == nil)
                if let a = asked { Self.remember(s.id, route: route, mode: a) }
                // The stream screen waits for the one before it to finish leaving, and a rig
                // picked up again can be ready sooner than that.
                var waited = 0
                while s.transport == .nvst, screen == nil, waited < 25 {
                    try await Task.sleep(nanoseconds: 100_000_000)
                    waited += 1
                }
                connect(s)
            } catch {
                // A request cancelled in flight throws URLError(.cancelled), not
                // CancellationError. Either way this attempt was called off: say nothing.
                if Task.isCancelled || error is CancellationError || (error as? URLError)?.code == .cancelled { return }
                let e = error as? SessionError
                trace?.record(.failed, TraceFields(http: e?.http, status: e?.statusCode, note: "before the rig was ready"))
                if let e, e.gone, let over = lastResume {
                    // Nothing is left to connect to or to end. Try Again starts the game fresh
                    // instead of asking for the same session again.
                    goneId = over.sessionId
                    session = nil
                    lastResume = nil
                }
                // Only an answer from the session service says anything about the way the rig
                // was asked for. With the network down, asking another way only led to 1080p.
                // Nor does a rig that is gone, unless it went while it was asked the other way:
                // the game was only just started then, and starts again.
                end(error.localizedDescription, error: true, fallback: e.map { !$0.gone || otherWayFrom?.fresh == true } ?? false)
            }
        }
    }

    private func noteDlss() {
        let lines = DlssLine.lines(asked: dlssAsked, granted: session?.dlss ?? DlssGrant(), state: dlssState)
        if dlss != lines { dlss = lines }
    }

    // MARK: What each session was started with

    private static let modesKey = "sessionModes"
    private static let sinceKey = "sessionSince"

    /// When a session got its rig, kept so that one picked up again counts on from there.
    /// `fresh` is one that got it just now.
    static func since(_ id: String, fresh: Bool) -> Date? {
        var all = UserDefaults.standard.dictionary(forKey: sinceKey) as? [String: Double] ?? [:]
        if let at = all[id] { return Date(timeIntervalSince1970: at) }
        guard fresh, !id.isEmpty else { return nil }
        let now = Date()
        all[id] = now.timeIntervalSince1970
        UserDefaults.standard.set(Dictionary(uniqueKeysWithValues: all.sorted { $0.value > $1.value }.prefix(20).map { ($0.key, $0.value) }), forKey: sinceKey)
        return now
    }

    /// Kept per session, so resuming it (after Home, or after the app was closed) asks for
    /// the same way in and the same mode, not the TV client's 1080p60.
    static func remember(_ id: String, route: Route, mode: (width: Int, height: Int, fps: Int)) {
        guard !id.isEmpty else { return }
        var all = UserDefaults.standard.dictionary(forKey: modesKey) as? [String: String] ?? [:]
        all[id] = "\(route.rawValue)|\(mode.width)|\(mode.height)|\(mode.fps)|\(Int(Date().timeIntervalSince1970))"
        UserDefaults.standard.set(newest(all), forKey: modesKey)
    }

    /// The 20 sessions remembered last. Emptying the list when it was full also forgot the
    /// session still running. An entry from before times were kept counts as the oldest.
    nonisolated static func newest(_ all: [String: String], keep: Int = 20) -> [String: String] {
        guard all.count > keep else { return all }
        func time(_ entry: String) -> Int {
            let p = entry.split(separator: "|")
            return p.count == 5 ? Int(p[4]) ?? 0 : 0
        }
        return Dictionary(uniqueKeysWithValues: all.sorted { time($0.value) > time($1.value) }.prefix(keep).map { ($0.key, $0.value) })
    }

    static func recall(_ id: String) -> (route: Route, mode: (width: Int, height: Int, fps: Int))? {
        guard let s = (UserDefaults.standard.dictionary(forKey: modesKey) as? [String: String])?[id] else { return nil }
        let p = s.split(separator: "|").map(String.init)
        guard p.count == 4 || p.count == 5, let r = Route(rawValue: p[0]), let w = Int(p[1]), let h = Int(p[2]), let f = Int(p[3]) else { return nil }
        return (r, (w, h, f))
    }

    /// The old native stream's TEARDOWN must reach the rig before anything is claimed again,
    /// or it lands after the claim and ends the new stream (the in-game resolution and frame
    /// rate switch did exactly that). The rig also needs a moment after it to let the seat go.
    /// Neither is waited for longer than needed: a game started minutes after the last one
    /// starts at once.
    private func settleNative() async throws {
        guard let closing = nativeClosing else { return }
        await BoundedWait.finish(of: closing, within: 4)
        let since = nativeClosedAt.map { ProcessInfo.processInfo.systemUptime - $0 } ?? 0
        if since < 1.5 { try await Task.sleep(nanoseconds: UInt64((1.5 - since) * 1_000_000_000)) }
        if nativeClosing == closing { nativeClosing = nil }
    }

    private func startFresh(_ g: Game) {
        lastResume = nil
        nativeWay = nil
        otherWayFrom = nil
        claimed = false
        waySaid = false
        way = RouteHealth()
        lastLive = nil
        playingSince = nil
        endMark = nil
        sessionEndsAt = nil
        launchKnown = Set(app.sessions.map(\.sessionId))
        if let old = session?.id { launchKnown.insert(old) }
        route = .web
        routeFresh = false
        let v = settings.variant(for: g)
        begin(g, step: app.isEnding ? "Finishing your last session" : "Requesting a rig") { [self] cm in
            // A session ended a moment ago still counts against the account until the server
            // lets it go, and a new one is refused meanwhile (7a1adc8: 403 right after End).
            var waited = 0
            while app.isEnding, waited < 30 {
                phase = .starting("Finishing your last session")
                try await Task.sleep(nanoseconds: 1_000_000_000)
                waited += 1
            }
            phase = .starting("Requesting a rig")
            let t = target()
            var ask = LaunchRequest(appId: v?.id ?? g.id, width: t.width, height: t.height, fps: t.fps)
            ask.title = g.title
            ask.accountLinked = v?.owned ?? true
            // The safe retry asks for nothing the rig could fail to apply.
            ask.dlss = safeAttempt ? DlssOverrides() : settings.dlss
            dlssAsked = ask.dlss
            ask.finerHud = !safeAttempt && settings.finerHud
            ask.reflex = settings.reflex
            ask.saveSettings = settings.saveGameSettings
            askedHeight = t.height
            var s: CloudSession?
            let wantsNative = NativeRequest.wanted(width: t.width, height: t.height, fps: t.fps)
            if routes(t).contains(.native) {
                s = try await tryNative(cm, ask)
            }
            if s == nil {
                if wantsNative {
                    // The native stream didn't work. The TV client gets 1080p at 60 fps at most.
                    let c = tvCap(t)
                    pendingNote = "\(name(t.height, t.fps)) didn\u{2019}t start this time, so you\u{2019}re playing in \(name(c.height, c.fps))"
                    ask.width = c.width
                    ask.height = c.height
                    ask.fps = c.fps
                    askedHeight = c.height
                }
                s = try await startWeb(cm, ask)
            }
            session = s
            return try await waitForSeat(cm, s!)
        }
    }

    /// Called off while the request was on its way, but the rig was made anyway: give it back,
    /// or it would block the next launch. Checked before anything about the launch is noted,
    /// as another one may have started meanwhile.
    private func giveBackIfCalledOff(_ made: CloudSession, _ cm: Cloudmatch) throws {
        guard Task.isCancelled else { return }
        endForSure(made.id, cm, [made.controlBase] + places().map(\.url))
        throw CancellationError()
    }

    /// Asks as the native client: 4K at 60 fps, then 1440p at 120 fps where the display
    /// shows it, then 1440p at 60 (see `NativeRequest.ladder`). A refusal of a mode steps down,
    /// one fresh allocation at a time. Nil when it gave no rig, or one with no native endpoint;
    /// the caller then asks as the TV client. An account refusal stops everything.
    private func tryNative(_ cm: Cloudmatch, _ base: LaunchRequest) async throws -> CloudSession? {
        let ladder = NativeRequest.ladder(width: base.width, height: base.height, fps: base.fps, displayMaxFps: Capabilities.maxFps)
            .filter { $0.height <= (nativeMaxHeight ?? .max) }
        guard !ladder.isEmpty else { return nil }
        let spots = places()
        let channels = settings.audioLayout.channels(carried: NativeEngine.audioChannels)
        var why: String?
        do {
            let (s, got, rung) = try await ModeLadder.run(
                ladder, places: spots.count,
                attempt: { [self] (mode: ModeRequest, i: Int) async throws -> CloudSession in
                    var a = base
                    a.width = mode.width
                    a.height = mode.height
                    a.fps = mode.fps
                    a.route = .native
                    a.audioChannels = channels
                    trace?.record(.allocate, TraceFields(width: mode.width, height: mode.height, fps: mode.fps, n: i, note: "as native client"))
                    return try await cm.create(base: spots[i].url, a)
                },
                onRefused: { [self] mode, error in
                    let e = error as? SessionError
                    why = e?.detail ?? e?.message
                    trace?.record(.refused, TraceFields(width: mode.width, height: mode.height, fps: mode.fps, http: e?.http, status: e?.statusCode, note: "as native client"))
                },
                onRung: { [self] mode, _ in phase = .starting("Trying \(name(mode.height, mode.fps))") }
            )
            try giveBackIfCalledOff(s, cm)
            route = .native
            routeFresh = true
            nativeAudio = channels
            asked = (got.width, got.height, got.fps)
            askedHeight = got.height
            trace?.record(.accepted, TraceFields(width: got.width, height: got.height, fps: got.fps, n: rung, note: "as native client"))
            settings.note4k("Asked as the native client for \(name(got.height, got.fps)), got a rig")
            if rung > 0 || got.height < base.height || got.fps < base.fps { pendingNote = "\(name(base.height, base.fps)) didn\u{2019}t start for this game, so you\u{2019}re playing in \(name(got.height, got.fps))" }
            return s
        } catch let e as SessionError {
            try Task.checkCancellation()
            if e.account { throw e }
            skipped.insert(.native)
            settings.note4k("Asked as the native client, refused: \(why ?? e.detail ?? e.message)")
            return nil
        }
    }

    /// Asks as the web client. If the mode is turned down, tries the same size at 60 fps,
    /// then each smaller size (see `ModeLadder`). What the service accepted is what the
    /// stream then asks the rig for.
    private func startWeb(_ cm: Cloudmatch, _ ask: LaunchRequest) async throws -> CloudSession {
        let wanted = ModeRequest(width: ask.width, height: ask.height, fps: ask.fps)
        let spots = places()
        let (s, got, rung) = try await ModeLadder.run(
            ModeLadder.candidates(for: wanted), places: spots.count,
            attempt: { [self] (mode: ModeRequest, i: Int) async throws -> CloudSession in
                var a = ask
                a.width = mode.width
                a.height = mode.height
                a.fps = mode.fps
                a.route = .web
                trace?.record(.allocate, TraceFields(width: mode.width, height: mode.height, fps: mode.fps, n: i, note: "as TV client"))
                return try await cm.create(base: spots[i].url, a)
            },
            onRefused: { [self] mode, error in
                let e = error as? SessionError
                trace?.record(.refused, TraceFields(width: mode.width, height: mode.height, fps: mode.fps, http: e?.http, status: e?.statusCode))
            },
            onRung: { [self] mode, _ in phase = .starting("Trying \(name(mode.height, mode.fps))") }
        )
        try giveBackIfCalledOff(s, cm)
        route = .web
        asked = (got.width, got.height, got.fps)
        askedHeight = got.height
        trace?.record(.accepted, TraceFields(width: got.width, height: got.height, fps: got.fps, n: rung))
        if rung > 0 { notice = "\(name(ask.height, ask.fps)) didn\u{2019}t start for this game, so you\u{2019}re playing in \(name(got.height, got.fps))" }
        return s
    }

    /// Takes over a session running elsewhere (or left running here). `failed` is the mode it
    /// was just asked for without a picture coming up, when this is the next way to try.
    func resume(_ a: ActiveSession, game g: Game?, insteadOf failed: (width: Int, height: Int, fps: Int)? = nil) {
        if session?.id != a.sessionId {
            // What it was asked for when it began isn't known any more.
            dlssAsked = DlssOverrides()
            way = RouteHealth()
        }
        lastResume = a
        nativeWay = nil
        otherWayFrom = nil
        let step = a.status == 1 ? "Waiting for your session" : "Taking over your session"
        begin(g ?? app.game(for: a), step: step) { [self] cm in
            phase = .starting(step)
            trace?.record(.allocate, TraceFields(note: "resume"))
            cm.onQueue = { [weak self] position in
                Task { @MainActor in
                    guard let self, self.cloud === cm, let p = self.phase, !self.isEnded(p), p != .live else { return }
                    self.phase = position > 0 ? .queued(position) : .starting("Waiting for your session")
                }
            }
            noteAnswers(cm)
            // Resume at the mode the session runs at, not the one in Settings: a rig asked to come
            // back at another size can fail to. Settings stay as they are for the next game.
            // The way and mode this TV started the session with, when it did: picked up any
            // other way, the rig came back as the TV client at 60 fps in its colours.
            // The safe retry asks for 1080p at 60 fps, whatever the session was started with.
            let known = safeAttempt ? nil : Self.recall(a.sessionId)
            // A session this TV started is claimed exactly as it was started. Only one from
            // elsewhere adopts the mode its listing shows: adopting a known one too replaced
            // the remembered mode in the request with the listing's, while the stream and
            // the HDMI rate were then set up for the remembered one.
            let s = try await cm.claim(placed(a), claimRequest(a.appId, keep: known?.route, mode: known?.mode),
                                       adopt: known == nil && !safeAttempt, allowNative: nativeAllowed)
            // What the claim really asked for wins over the session's listing, which can
            // still show an older mode, and over the request passed in, which adopting can
            // replace (35067a9 set a session from another device up at the Settings mode).
            if let r = cm.claimed, r.width > 0, r.height > 0 {
                let w = r.width, h = r.height, f = r.fps
                asked = (w, h, f)
                askedHeight = h
                route = s.transport == .nvst ? .native : .web
                let m = settings.mode
                if let failed, failed.height != h || failed.fps != f {
                    pendingNote = "\(name(failed.height, failed.fps)) didn\u{2019}t start this time, so you\u{2019}re playing in \(name(h, f))"
                } else if failed == nil, !safeAttempt, m.height != h || m.fps != f { pendingNote = "This game was started in \(name(h, f)) and stays that way until you start it again" }
            }
            trace?.record(.seatReady, TraceFields(width: s.width, height: s.height, fps: s.fps, note: "resume"))
            return s
        }
    }

    /// The session with every region that may know it, for when its rig has forgotten it.
    private func placed(_ a: ActiveSession) -> ActiveSession {
        var a = a
        a.hosts += (places().map(\.url) + [app.streamingBase]).map(Cloudmatch.host(of:))
        return a
    }

    /// Puts what each place says about a session being picked up in this launch's log.
    private func noteAnswers(_ cm: Cloudmatch) {
        cm.onAnswer = { [weak self, weak cm] fields in
            Task { @MainActor in
                guard let self, let cm, self.cloud === cm else { return }
                self.trace?.record(.allocate, fields)
            }
        }
    }

    /// The request for a session that already exists. It is only asked for in a 4K way that
    /// has worked before, or the one it was started with.
    private func claimRequest(_ appId: String, keep: Route?, mode: (width: Int, height: Int, fps: Int)? = nil) -> LaunchRequest {
        let t = mode ?? target()
        route = .web
        let ways = routes(t)
        if let keep, ways.contains(keep) { route = keep }
        else if let r = ways.first(where: { $0 == settings.route4k }) { route = r }
        routeFresh = false
        let m = route == .web ? tvCap(t) : t
        askedHeight = m.height
        var ask = LaunchRequest(appId: appId, width: m.width, height: m.height, fps: m.fps)
        ask.route = route
        ask.saveSettings = settings.saveGameSettings
        ask.audioChannels = nativeAudio
        ask.finerHud = !safeAttempt && settings.finerHud
        ask.reflex = settings.reflex
        asked = (ask.width, ask.height, ask.fps)
        claimed = true
        return ask
    }

    private func waitForSeat(_ cm: Cloudmatch, _ first: CloudSession) async throws -> CloudSession {
        var s = first
        var misses = 0
        while !s.ready {
            guard (1...3).contains(s.status) else { throw SessionError(message: "The session ended before it was ready.") }
            if s.adsRequired {
                // A place in the queue that was asked for just now is given back. Left
                // there, it would never start and would block every other launch.
                if lastResume == nil { await cm.stop(base: s.controlBase, id: s.id) }
                throw SessionError(message: "Your membership shows ads in the queue, which this app can\u{2019}t play. A paid membership skips them.")
            }
            let q = s.queuePosition ?? 0
            if q > 0 { trace?.once(.queued, TraceFields(n: q)) }
            phase = q > 0 ? .queued(q) : .starting("Preparing your rig")
            try await Task.sleep(nanoseconds: q > 10 ? 4_000_000_000 : 1_500_000_000)
            do {
                s = try await cm.poll(s)
                // Only failures in a row count: a long queue sees the odd one.
                misses = 0
            } catch let e as SessionError where e.statusCode != 0 {
                throw e
            } catch {
                // Cancel stops the request in flight, which then fails like any other. Counted
                // as a miss, it brought the waiting screen back after it had been left.
                if Task.isCancelled { throw CancellationError() }
                misses += 1
                if misses > 20 { throw error }
            }
            try Task.checkCancellation()
            session = s
        }
        trace?.record(.seatReady, TraceFields(width: s.width, height: s.height, fps: s.fps))
        return s
    }

    // MARK: The stream

    private func connect(_ s: CloudSession) {
        phase = .connecting("Connecting to the rig")
        bitrate = settings.bitrateChoice
        if s.transport == .nvst { connectNative(s); return }
        let m = settings.mode
        // A claimed session can still list the mode it had before, so what was just asked
        // for wins there. A new session's own answer is the better source.
        let width = (claimed ? asked?.width : nil) ?? s.width ?? asked?.width ?? m.width
        let height = (claimed ? asked?.height : nil) ?? s.height ?? asked?.height ?? m.height
        let fps = (claimed ? asked?.fps : nil) ?? s.fps ?? asked?.fps ?? 60
        let codec: CodecChoice = safeAttempt ? .h264 : (codecOverride ?? settings.codec)
        HardwareDecoders.allowSoftwareAV1 = codec == .av1
        streamFps = min(fps, Capabilities.maxFps)
        let e = StreamEngine(session: s, config: StreamConfig(
            width: width, height: height, fps: streamFps,
            maxKbps: settings.bitrateMbps * 1000, codec: codec.rawValue
        ))
        e.trace = trace
        e.muted = muted
        e.onProgress = { [weak self, weak e] step in
            Task { @MainActor in
                guard let self, self.engine === e, self.phase != .live, !(self.phase.map(self.isEnded) ?? true) else { return }
                self.phase = .connecting(step)
            }
        }
        e.onVideo = { [weak self, weak e] track in
            Task { @MainActor in if let self, self.engine === e { self.video = track } }
        }
        e.onStats = { [weak self, weak e] stats in
            Task { @MainActor in
                guard let self, let e, self.engine === e else { return }
                self.inputStats = e.inputStats
                self.update(stats)
            }
        }
        // The server is ready for input: send every controller's state now, so a stick
        // already held doesn't wait for the next change or the keep-alive.
        e.onInputReady = { [weak self, weak e] in
            Task { @MainActor in
                guard let self, let e, self.engine === e else { return }
                self.pads.reportAll()
                self.inputStats = e.inputStats
            }
        }
        e.onTimeWarning = { [weak self, weak e] left in
            Task { @MainActor in if let self, let e, self.engine === e { self.sessionEnds(in: left) } }
        }
        e.onFailed = { [weak self, weak e] message in
            Task { @MainActor in if let self, self.engine === e { self.end(message, error: true) } }
        }
        e.onOffered = { [weak self, weak e] in
            // The pre-offer clock belongs to the engine. From the offer on, give the picture
            // its own deadline.
            Task { @MainActor in if let self, let e, self.engine === e { self.armWatchdog(e, seconds: SignalingPolicy.standard.firstPicture) } }
        }
        e.onRumble = { [weak self, weak e] slot, low, high, seconds in
            Task { @MainActor in
                if let self, let e, self.engine === e { self.pads.rumble(slot: slot, low: low, high: high, seconds: seconds) }
            }
        }
        engine = e
        pads.send = { [weak e] slot, connected, buttons, lt, rt, lx, ly, rx, ry in
            e?.sendGamepad(slot: slot, connected: connected, buttons: buttons, lt: lt, rt: rt, lx: lx, ly: ly, rx: rx, ry: ry)
        }
        pads.sendMouse = { [weak e] dx, dy, wheel, buttons in
            e?.sendMouse(dx: dx, dy: dy, wheel: wheel, buttons: buttons)
        }
        applyFeel()
        pads.start()
        // Controllers relayed by a Kumori Link box join like local ones.
        KumoriLink.shared.onReport = { [weak self] slot, report in self?.pads.remote(slot, report) }
        for (slot, report) in KumoriLink.shared.reports.sorted(by: { $0.key < $1.key }) { pads.remote(slot, report) }
        e.start()
        // The engine ends a launch that gets no offer within its own budget. This is only a
        // backstop in case that never reports.
        // A session picked up from the list is already running, so its rig answers fast or
        // not at all: one started as the PC client never sends a WebRTC offer (a45faa4 log,
        // 00:35 and 00:36: sign-in acknowledged, then nothing for 80 s). Give it 40 s.
        armWatchdog(e, seconds: lastResume != nil && !everLive ? 40 : SignalingPolicy.standard.preOffer + 10)
    }

    /// The rig said how long the session has left. Said once at each mark, as it may repeat it.
    private func sessionEnds(in seconds: Int) {
        if seconds > 0 { sessionEndsAt = Date().addingTimeInterval(Double(seconds)) }
        guard let mark = SessionEnd.mark(seconds: seconds), mark < endMark ?? .max else { return }
        endMark = mark
        notice = SessionEnd.words(seconds: seconds)
    }

    /// If no picture arrives in time, say how far the video got instead of spinning forever.
    private func armWatchdog(_ e: StreamEngine, seconds: Double) {
        watchdog?.cancel()
        watchdog = Task { [weak self, weak e] in
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            guard let self, let e, !Task.isCancelled, self.engine === e, self.phase != .live else { return }
            let where_ = MediaCheckpoint.from(offered: e.offered, packets: self.stats.packetsReceived, decoded: self.stats.framesDecoded, delivered: self.framesShown)
            self.trace?.record(.failed, TraceFields(codec: e.codec, note: "no picture in time"))
            self.end(where_.message(codec: e.codec), error: true)
        }
    }

    /// Streams a session asked for as the native client with the native receiver. Such a
    /// session never sends a WebRTC offer, so it is never handed to `StreamEngine`.
    private func connectNative(_ s: CloudSession) {
        // The server's mode first: it is what the rig was set up for. A claimed session can
        // still list the old one, so there what was just asked for wins.
        let width = (claimed ? asked?.width : nil) ?? s.width ?? asked?.width ?? settings.mode.width
        let height = (claimed ? asked?.height : nil) ?? s.height ?? asked?.height ?? settings.mode.height
        let fps = (claimed ? asked?.fps : nil) ?? s.fps ?? asked?.fps ?? 60
        guard !s.nativeEndpoints.isEmpty else {
            trace?.record(.failed, TraceFields(note: "native session without an RTSPS endpoint"))
            end("The rig didn\u{2019}t say where to connect. Try again.", error: true, detail: "no native stream address")
            return
        }
        guard let screen else {
            end("Kumori couldn\u{2019}t open the player. Try again.", error: true, fallback: false)
            return
        }
        let codec = Self.nativeCodec(safeAttempt ? .h264 : (codecOverride ?? settings.codec), fps: fps)
        // For HDMIMode: the rate this stream is set up for, as connect() records it.
        streamFps = min(fps, Capabilities.maxFps)
        // Until a bitrate is picked in Settings, the mode's own balanced rate is used (50 Mbps
        // for 4K60, 38 Mbps for 1440p120). A picked 50 Mbps is a choice like any other.
        let chosen = settings.bitrateChosen ? settings.bitrateMbps : nil
        let options = NativeStreamOptions(
            sessionID: s.id, endpoints: s.nativeEndpoints, width: width, height: height, fps: fps,
            codec: codec, bitrateKbps: NativeRequest.bitrateKbps(width: width, height: height, fps: fps, chosenMbps: chosen),
            // The rate the HDMI output is switched to for this stream, not the fastest the TV
            // could take: the rig paces its frames to the refresh we report, and 7a1adc8
            // reported 120 Hz to a 60 Hz output.
            audioChannelCount: nativeAudio, displayFPS: Self.displayRate(for: fps), muted: muted,
            way: nativeWay ?? .preferred,
            findsWay: !safeAttempt && otherWayFrom == nil && !WaysMemory.isUseless(waysZone(s)), finerHud: s.finerHud
        )
        screen.reset()
        screen.refreshNanos = UInt64(1_000_000_000 / Self.displayRate(for: fps))
        screen.onFirst = { [weak self] in self?.frameShown() }
        let n = NativeEngine(options: options, feed: screen)
        n.trace = trace
        n.muted = muted
        n.onProgress = { [weak self, weak n] step in
            guard let self, let n, self.native === n, self.phase != .live, !(self.phase.map(self.isEnded) ?? true) else { return }
            self.phase = .connecting(step)
            // The rig is sending: give the picture its own deadline.
            if n.playing { self.armNativeWatchdog(n, seconds: SignalingPolicy.standard.firstPicture) }
        }
        n.onStats = { [weak self, weak n] stats in
            guard let self, let n, self.native === n else { return }
            self.inputStats = n.input
            self.update(stats)
            self.askWhoPlays(packets: stats.packetsReceived)
        }
        // As on the other route: a stick already held shouldn't wait for the next report.
        n.onInputReady = { [weak self, weak n] in
            if let self, let n, self.native === n { self.pads.reportAll() }
        }
        n.onFailed = { [weak self, weak n] message in
            if let self, let n, self.native === n {
                // The receiver's own words ("RTSP SETUP failed: 454") are for the logs.
                self.end(self.liveSince == nil ? "The stream didn\u{2019}t start. Try again in a moment." : "The connection to the rig was lost.",
                         error: true, detail: "native: \(message)")
            }
        }
        n.onTerminated = { [weak self, weak n] message, paused in
            // A paused session is still there to go back to, so its screen offers that.
            guard let self, let n, self.native === n else { return }
            if !paused, n.mayMindWays(endedByRig: true), self.goBackWithoutWays(message) { return }
            self.end(message, error: paused || self.liveSince == nil, fallback: !paused)
        }
        n.onTaken = { [weak self, weak n] in
            guard let self, let n, self.native === n else { return }
            if n.mayMindWays(endedByRig: true), self.goBackWithoutWays("taken over") { return }
            self.taken()
        }
        n.onWaysUseless = { [weak self, weak n] in
            if let self, let n, self.native === n { WaysMemory.note(self.waysZone(s)) }
        }
        n.onTimeLeft = { [weak self, weak n] left in
            if let self, let n, self.native === n { self.sessionEnds(in: left) }
        }
        n.onDlssState = { [weak self, weak n] state in
            guard let self, let n, self.native === n else { return }
            self.dlssState = state
            self.noteDlss()
        }
        n.onRumble = { [weak self, weak n] slot, low, high, seconds in
            if let self, let n, self.native === n { self.pads.rumble(slot: slot, low: low, high: high, seconds: seconds) }
        }
        native = n
        pads.send = { [weak n] slot, connected, buttons, lt, rt, lx, ly, rx, ry in
            n?.sendGamepad(slot: slot, connected: connected, buttons: buttons, lt: lt, rt: rt, lx: lx, ly: ly, rx: rx, ry: ry)
        }
        // Mouse mode on the native stream (7a1adc8 sent it nowhere).
        pads.sendMouse = { [weak n] dx, dy, wheel, buttons in
            n?.sendMouse(dx: dx, dy: dy, wheel: wheel, buttons: buttons)
        }
        applyFeel()
        pads.start()
        // Controllers relayed by a Kumori Link box join like local ones.
        KumoriLink.shared.onReport = { [weak self] slot, report in self?.pads.remote(slot, report) }
        for (slot, report) in KumoriLink.shared.reports.sorted(by: { $0.key < $1.key }) { pads.remote(slot, report) }
        n.start()
        // The handshake has its own timeouts. This is the backstop for a rig that never answers.
        armNativeWatchdog(n, seconds: SignalingPolicy.standard.preOffer + 10)
    }

    /// Where a session's rig is, by the service's name for it. The rigs there are taken to be alike in what
    /// they put up with.
    private func waysZone(_ s: CloudSession) -> String {
        let host = Cloudmatch.host(of: s.controlBase)
        return Cloudmatch.isZoneHost(host) ? host : Cloudmatch.host(of: app.streamingBase)
    }

    /// The rig may have minded being asked by several ways. It is gone back to without that, and nothing
    /// else is held against it.
    private func goBackWithoutWays(_ message: String) -> Bool {
        guard let s = session, s.ready else { return false }
        WaysMemory.note(waysZone(s))
        trace?.record(.failed, TraceFields(codec: native?.codec, note: "native: failed after several ways were asked, going back without"))
        Self.log.notice("several ways failed: \(message, privacy: .public)")
        menuOpen = false
        reconnect(s, "Trying another way", mode: asked)
        return true
    }

    /// The refresh the picture is shown at for a stream at `fps`: the stream's own rate, which
    /// the HDMI output is matched to, within what the display offers.
    nonisolated static func displayRate(for fps: Int, displayMax: Int = Capabilities.maxFps) -> Int {
        max(24, min(fps, displayMax))
    }

    /// The codec to ask the native stream for. Automatic means AV1 where this Apple TV decodes
    /// it in hardware (7a1adc8, 4K60: AV1 decoded in 6 to 7 ms a frame), HEVC elsewhere. Above
    /// 60 fps HEVC, until AV1 at 120 has been seen to decode natively (on WebRTC it didn't).
    nonisolated static func nativeCodec(_ choice: CodecChoice, fps: Int, av1Hardware: Bool = HardwareDecoders.av1Hardware) -> NativeStreamVideoCodec {
        switch choice {
        case .h264: return .h264
        case .hevc: return .h265
        case .auto, .av1: return fps <= 60 && av1Hardware ? .av1 : .h265
        }
    }

    private func armNativeWatchdog(_ n: NativeEngine, seconds: Double) {
        watchdog?.cancel()
        watchdog = Task { [weak self, weak n] in
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1_000_000_000))
            guard let self, let n, !Task.isCancelled, self.native === n, self.phase != .live else { return }
            let at = n.lastStage.map { "\($0.rawValue)" } ?? "before connecting"
            // The note is fixed text; the last step reached is in the log (NativeEngine).
            self.trace?.record(.failed, TraceFields(codec: n.codec, note: "native: no picture in time"))
            self.end(n.playing ? "The rig started the stream, but no picture arrived. Try again."
                               : "The stream didn\u{2019}t start. Try again in a moment.",
                     error: true, detail: n.playing
                         ? "native: no picture, \(self.stats.packetsReceived) packets, \(self.stats.framesDecoded) frames decoded"
                         : "native: stopped at \(at)")
        }
    }

    /// The first picture is up: hand the controller to the game.
    private func goLive() {
        guard phase != .live, !(phase.map(isEnded) ?? true) else { return }
        phase = .live
        watchdog?.cancel()
        trace?.once(.live, TraceFields(width: stats.width > 0 ? stats.width : nil, height: stats.height > 0 ? stats.height : nil, codec: stats.codec))
        routeFresh = false
        // The controller's note waits for the picture, so a launch that fails doesn't use up
        // the one time the menu hint is shown, and anything about this launch comes first.
        if let n = pendingNote { notice = n } else if notice == nil, let n = Self.padNote() { notice = n }
        pendingNote = nil
        if liveSince == nil { liveSince = Date() }
        if playingSince == nil { playingSince = liveSince }
        if let asked { lastLive = (route, asked) }
        native?.way.keep()
        otherWayFrom = nil
        everLive = true
        // A new picture: a new entry for the history, with its own numbers.
        liveStartedAt = Date()
        recorded = false
        tally = StreamTally()
        lastTallyAt = nil
        health.reset()
        way.begin(now: ProcessInfo.processInfo.systemUptime)
        belowTarget = nil
        lowNoticeShown = false
        StreamHistory.shared.clearSamples()
        startSafetyTimer()
        // The time left is counted down from a fresh number.
        Task { await app.refreshMembership() }
        // Puts the TV in 1440p or 1080p at 120 Hz for a 120 fps stream, where the box allows it.
        HDMIMode.streamStarted(fps: streamFps, width: stats.width > 0 ? stats.width : asked?.width ?? settings.mode.width)
    }

    private func update(_ incoming: StreamStats) {
        var s = incoming
        let now = ProcessInfo.processInfo.systemUptime
        // The number in the overlay is what reached the screen. The decoder's rate stays
        // beside it, so the two can be told apart.
        s.decodedFps = incoming.fps
        s.targetFps = streamFps
        s.refreshHz = HDMIMode.currentRefresh ?? Double(UIScreen.main.maximumFramesPerSecond)
        if let feed = screen, framesShown > 0 {
            let c = feed.counters()
            if let last = feedSample, now - last.at >= 0.5, c.presented >= last.presented {
                s.shownFps = Double(c.presented - last.presented) / (now - last.at)
                feedSample = (now, c.presented)
            } else {
                s.shownFps = stats.shownFps
                if feedSample == nil || c.presented < (feedSample?.presented ?? 0) { feedSample = (now, c.presented) }
            }
            s.framesShown = Int(clamping: c.presented)
            s.framesDroppedHere = Int(clamping: c.dropped)
        }
        if let shown = s.shownFps { s.fps = shown }
        stats = s
        if phase == .live {
            judge(s, now: now)
            if judgeWay(s, now: now) { return }
        }
        if s.packetsReceived > 0 { trace?.once(.firstPackets, TraceFields(codec: s.codec)) }
        if s.framesDecoded > 0 {
            trace?.once(.firstDecoded, TraceFields(width: s.width, height: s.height, codec: s.codec))
            // A decoded frame is the old signal for "playing". The renderer's first frame
            // usually comes first; either one is enough.
            goLive()
        }
        // On 8152e81 a 1080p 120 fps AV1 stream got packets for 27 s and decoded none, while
        // 60 fps AV1 played. Rather than a black screen, switch that stream to HEVC.
        if phase != .live, liveSince == nil, codecOverride == nil, streamFps > 60,
           s.codec?.uppercased().contains("AV1") == true, s.packetsReceived > 600, s.framesDecoded == 0,
           let session, session.ready {
            codecOverride = .hevc
            Self.log.error("av1 at \(self.streamFps, privacy: .public) fps: \(s.packetsReceived, privacy: .public) packets, no frames decoded; reconnecting with HEVC")
            pendingNote = "AV1 didn\u{2019}t play at \(streamFps) fps on this Apple TV, so this game uses HEVC"
            reconnect(session, "Switching to HEVC", mode: asked)
            return
        }
        // 120 Hz decoding works the Apple TV hard. Say so once if it gets too hot.
        if phase == .live, !warnedHot, ProcessInfo.processInfo.thermalState == .critical {
            warnedHot = true
            Self.log.error("thermal state critical while streaming at \(self.streamFps, privacy: .public) fps, HDMI \(HDMIMode.currentLabel, privacy: .public)")
            if notice == nil { notice = "Your Apple TV is running hot, so try 60 fps if the game stutters" }
        }
        // A few seconds in, compare the picture with what was asked for. A 4K way of asking
        // that really gave 4K is kept. One that gave less is not used again.
        // (Asking as the PC client is kept while it gives more than the TV client's 1080p.)
        guard s.height > 0 else { return }
        sizeChecks += 1
        guard sizeChecks == 3 else { return }
        guard route == .desktop || route == .native else {
            // A running session can refuse to change size. Say so, so the menu and the
            // picture don't quietly disagree.
            if claimed, askedHeight > 0, notice == nil, abs(s.height - askedHeight) > askedHeight / 10 {
                notice = "This game is still running in \(lines(s.height)), so end it and start it again to play in \(lines(askedHeight))"
            }
            return
        }
        let ok = askedHeight <= 1080 || s.height > 1080
        settings.markRoute(route, worked: ok)
        settings.note4k("Asked as \(route.name) for \(askedHeight)p, playing at \(s.width) × \(s.height)")
        guard notice == nil else { return }
        if !ok || s.height < askedHeight - askedHeight / 10 {
            notice = "GeForce NOW is sending \(lines(s.height)) for this game, not \(lines(askedHeight))"
        }
    }

    /// A stream asked for in one of the 4K ways failed before any picture. Remember that and
    /// start again the next way. A stream that was already playing is left alone.
    private func fallBack(_ message: String) -> Bool {
        if route == .native, let native, native.mayMindWays(), goBackWithoutWays(message) { return true }
        guard route != .web, liveSince == nil else { return false }
        let g = game
        let (r, fresh) = otherWayFrom ?? (lastResume, routeFresh)
        guard r != nil || (fresh && g != nil) else { return false }
        // Reconnecting to a rig that has streamed this way already. After a drop the network is
        // the likely cause, and the TV client's 1080p would be a worse picture for nothing. After
        // a mode change, the mode that did play is the one to go back to.
        if let last = lastLive, last.route == route {
            guard let s = session, s.ready, let asked, asked != last.mode else { return false }
            settings.note4k("\(name(asked.height, asked.fps)) didn\u{2019}t start on a running session: \(message)")
            let back = name(last.mode.height, last.mode.fps)
            pendingNote = "\(name(asked.height, asked.fps)) didn\u{2019}t start, so you\u{2019}re back in \(back)"
            reconnect(s, "Going back to \(back)", mode: last.mode)
            return true
        }
        settings.note4k("\(route.name.prefix(1).uppercased() + route.name.dropFirst()) failed before the first picture: \(message)")
        // The rig answered but sent no picture. It is still there, so it is asked the other way
        // before a new one is.
        if let native, native.silent, otherWayFrom == nil, let s = session, s.ready {
            otherWayFrom = (r, fresh)
            nativeWay = native.way.other
            trace?.record(.failed, TraceFields(codec: native.codec, note: "native: no packet of the picture, asking the rig the other way"))
            reconnect(s, "Trying another way", mode: asked)
            return true
        }
        let s = session
        let cm = cloud
        // A native 4K stream that failed steps down to native 1440p once, on a new rig,
        // before the TV client's 1080p. A rig that sends nothing at 4K sends nothing at 1440p.
        if route == .native, fresh, r == nil, otherWayFrom == nil, let g, askedHeight > 1440, nativeMaxHeight == nil {
            nativeMaxHeight = 1440
            stopEngine()
            routeFresh = false
            phase = .starting("Trying 1440p")
            job?.cancel()
            job = Task {
                if let s, let cm { await cm.stop(base: s.controlBase, id: s.id) }
                try? await Task.sleep(nanoseconds: 1_500_000_000)
                if !Task.isCancelled { startFresh(g) }
            }
            return true
        }
        settings.markRoute(route, worked: false)
        skipped.insert(route)
        stopEngine()
        route = .web
        routeFresh = false
        if let r, !fresh {
            resume(r, game: g, insteadOf: asked)
            return true
        }
        phase = .starting("Trying another way")
        job?.cancel()
        job = Task {
            if let s, let cm { await cm.stop(base: s.controlBase, id: s.id) }
            try? await Task.sleep(nanoseconds: 1_500_000_000)
            if !Task.isCancelled, let g { startFresh(g) }
        }
        return true
    }

    /// `rate` is the bitrate to go on with, 0 for Automatic. It is agreed when a stream is set
    /// up, so another one alone reconnects too, in the mode that is playing.
    func change(to m: StreamMode, bitrate rate: Int) {
        let same = rate == bitrate
        settings.bitrateChoice = rate
        if m != playing || same { changeMode(m); return }
        menuOpen = false
        guard let s = session, s.ready, let phase, !isEnded(phase) else { return }
        pendingNote = nil
        reconnect(s, rate > 0 ? "Reconnecting at \(rate) Mbps" : "Reconnecting", mode: asked)
    }

    /// Makes the stream again as it is, on the same rig.
    func renew() {
        guard phase == .live, let s = session, s.ready else { return }
        menuOpen = false
        pendingNote = nil
        reconnect(s, "Reconnecting", mode: asked)
    }

    /// Takes another way to the rig when this one keeps losing packets: by itself while nobody
    /// plays yet, and only with a word about it once a game has gone on for a while. True when
    /// the stream is being made again.
    private func judgeWay(_ s: StreamStats, now: Double) -> Bool {
        guard native != nil, session?.ready == true, way.update(now: now, heldUp: s.packetsHeldUp) else { return false }
        if !menuOpen, way.free(now: now, touched: touchedAt) {
            way.take(now: now)
            Self.log.notice("packets keep getting lost, taking another way before anyone plays")
            renew()
            return true
        }
        let playedFor = playingSince.map { Date().timeIntervalSince($0) } ?? 0
        if !waySaid, playedFor >= RouteHealth.quietSeconds, notice == nil {
            waySaid = true
            notice = "High packet loss. Try Reconnect in the menu"
        }
        return false
    }

    /// Changes the resolution. With a game running, the stream reconnects to the same rig at
    /// the new size. The game itself keeps going.
    func changeMode(_ m: StreamMode) {
        // Picking the chosen mode again is a way to ask for it once more, when the stream
        // is playing at something else.
        if m == settings.mode {
            guard let now = playing, now != m else { return }
        }
        settings.mode = m
        menuOpen = false
        guard let s = session, s.ready, let phase, !isEnded(phase) else { return }
        pendingNote = nil
        // A rig given to the TV client goes no higher than 1080p at 60 fps, so say what will.
        if route == .web, NativeRequest.wanted(width: m.width, height: m.height, fps: min(m.fps, Capabilities.maxFps)),
           !(nativeAllowed && settings.route4k == .native) {
            let note = "To play in \(m.label), end this game and start it again"
            if let now = playing, now.height == 1080, now.fps == 60 {
                // The bitrate chosen with it can still be had.
                if settings.bitrateChoice != bitrate {
                    pendingNote = note
                    reconnect(s, "Reconnecting", mode: asked)
                } else {
                    notice = note
                }
                return
            }
            pendingNote = note
        }
        // A mode picked by hand ends the safe retry, which only ever asks for 1080p at 60 fps.
        safeAttempt = false
        reconnect(s, "Switching to \(m.label)")
    }

    /// Connects again to the rig in hand, asking for the mode that is chosen now.
    /// `mode` keeps a stream in the mode it is playing (a retry, a codec switch); without it
    /// the claim asks for the Settings mode, as a mode change from the menu wants.
    private func reconnect(_ s: CloudSession, _ step: String, mode: (width: Int, height: Int, fps: Int)? = nil) {
        let appId = lastResume?.appId ?? game.flatMap { settings.variant(for: $0)?.id } ?? game?.id ?? ""
        let a = ActiveSession(sessionId: s.id, appId: appId, base: s.controlBase, host: Cloudmatch.host(of: s.controlBase))
        // Kept so a 4K way that fails here can still fall back to the web client.
        lastResume = a
        let keep = route
        begin(game, step: step, again: true) { [self] cm in
            phase = .starting(step)
            noteAnswers(cm)
            return try await cm.claim(placed(a), claimRequest(appId, keep: keep, mode: mode))
        }
    }

    /// Starts the game again at 1080p, 60 fps, H.264, SDR: the mode to try when a launch
    /// fails, since every membership and route accepts it. Settings are left as they are.
    func retrySafe() {
        safeAttempt = true
        pendingNote = nil
        trace?.record(.select, TraceFields(width: 1920, height: 1080, fps: 60, codec: "H264", note: "safe mode"))
        // The player screen stays up throughout, so there is nothing to dismiss and present again.
        if let s = session, s.ready {
            reconnect(s, "Trying 1080p at 60 fps with H.264")
        } else if let r = lastResume {
            resume(r, game: game)
        } else if let g = game {
            startFresh(g)
        } else {
            finish()
        }
    }

    /// Hands the controllers the feel chosen in Settings or in the menu.
    func applyFeel() {
        pads.mouseSensitivity = settings.mouseSensitivity
        pads.vibration = Double(settings.vibration) / 100
        pads.deadZone = Double(settings.deadZone) / 100
    }

    func sampleRumble() { pads.sampleRumble() }

    /// Whether the error screen should offer the 1080p60 H.264 retry.
    var offerSafeRetry: Bool {
        guard !safeAttempt, game != nil || lastResume != nil, liveSince == nil else { return false }
        return settings.mode.height != 1080 || settings.mode.fps != 60 || settings.codec != .h264
    }

    func retry() {
        trace?.record(.select, TraceFields(note: "try again"))
        pendingNote = nil
        if let s = session, s.ready {
            reconnect(s, "Reconnecting", mode: safeAttempt ? nil : asked)
        } else if let r = lastResume {
            resume(r, game: game)
        } else if let g = game {
            play(g)
        } else {
            finish()
        }
    }

    /// Types text into the game: what was typed or dictated on the Apple TV's keyboard.
    func typeText(_ text: String, enter: Bool = false) {
        var keys = KeyText.keys(text)
        if enter { keys.append(KeyText.enter) }
        sendKeys(keys)
    }

    /// Presses one key in the game, like Enter or Backspace.
    func press(_ key: KeyText.Key) { sendKeys([key]) }

    private func sendKeys(_ keys: [KeyText.Key]) {
        guard !keys.isEmpty else { return }
        touched()
        if let native { native.sendKeys(keys) } else { engine?.sendKeys(keys) }
    }

    func refreshPicture() {
        engine?.requestKeyframe("user")
        native?.requestKeyframe()
    }

    // MARK: Ending

    /// Backs out of a stream that isn't up yet. A game that was already running in the cloud
    /// (a resume, a reconnect, a mode switch) is left running. Only a rig that was asked for
    /// just now is given back.
    func cancel() {
        trace?.record(.cancelled)
        if lastResume != nil { leave() } else { quit() }
    }

    /// The app is going to the background.
    func background() {
        if let phase, isEnded(phase) {
            dismiss()
        } else if session == nil && lastResume == nil {
            quit()
        } else {
            leave()
        }
    }

    /// Leaves the stream but keeps the game running in the cloud, to resume later.
    func leave() {
        if phase != nil { trace?.record(.left) }
        recordStream(endedBy: "left", message: nil)
        stopEngine()
        job?.cancel()
        finish()
        Task { await app.refreshSessions() }
    }

    /// Ends the session on the server. The screen goes back at once; the ending itself
    /// carries on behind it until the server no longer lists the session.
    func quit() {
        recordStream(endedBy: "ended", message: nil)
        let s = session
        let cm = cloud
        let resumed = lastResume
        // A fresh launch still asking for its rig: the request may already have reached the
        // server, and cancelling it here only loses the answer (bugs.md K-01).
        var requesting = false
        if resumed == nil, s?.ready != true, let p = phase {
            switch p {
            case .starting, .queued: requesting = true
            default: break
            }
        }
        let g = game
        let known = launchKnown.union(s.map { [$0.id] } ?? [])
        stopEngine()
        job?.cancel()
        finish()
        if requesting, let g { sweepOrphans(g, known: known) }
        if let s, let cm {
            var bases = [s.controlBase]
            if let r = resumed { bases += Cloudmatch.bases(r) }
            bases += places().map(\.url)
            endForSure(s.id, cm, bases)
        } else if let r = resumed {
            quit(r)
        } else {
            Task { await app.refreshSessions() }
        }
    }

    /// Ends a session for `g` that turned up after a launch was called off mid-request: a rig
    /// the server made though nobody is waiting for it, which would use play time and block
    /// the next launch. Looked for twice, as a new session takes a moment to be listed. Not
    /// once the same game was started again, as that launch may have picked it up.
    private func sweepOrphans(_ g: Game, known: Set<String>) {
        let ids = Set([g.id] + g.variants.map(\.id))
        Task { [weak self] in
            for seconds in [3, 8] as [UInt64] {
                try? await Task.sleep(nanoseconds: seconds * 1_000_000_000)
                guard let self, self.phase == nil || self.game?.id != g.id else { return }
                await self.app.refreshSessions()
                guard self.phase == nil || self.game?.id != g.id else { return }
                for a in self.app.sessions where ids.contains(a.appId) && !known.contains(a.sessionId) {
                    self.quit(a)
                }
            }
        }
    }

    /// Ends a session running elsewhere without opening it.
    func quit(_ a: ActiveSession) {
        endForSure(a.sessionId, Cloudmatch { [app] force in try await app.serviceToken(force: force) }, Cloudmatch.bases(a))
    }

    /// Asks the server to end a session, then checks that it is gone, and asks again where
    /// the server still lists it, up to three times. The session is off Home from the start.
    private func endForSure(_ id: String, _ cm: Cloudmatch, _ first: [String]) {
        app.hideWhileEnding(id)
        // End Game followed at once by Home suspended the app before the DELETE went out, and
        // the session kept running. Ask tvOS for the time to finish.
        let grant = BackgroundGrant(name: "End session")
        Task { [app] in
            defer { grant.finish() }
            var bases = first
            var accepted = false
            for round in 0..<3 {
                if await cm.end(id: id, bases: bases) { accepted = true }
                try? await Task.sleep(nanoseconds: round == 0 ? 1_000_000_000 : 2_500_000_000)
                await app.refreshSessions()
                guard let still = app.listedSession(id) else { break }
                // Still listed: ask where the list says it lives, then everywhere else again.
                bases = Cloudmatch.bases(still) + first
            }
            // The server took the end and only lists it as winding down: keep it off Home.
            // Still queued, ready or streaming: show it again, so it can be ended once more.
            // One it no longer lists at all is simply over.
            if accepted, let left = app.listedSession(id), ![1, 2, 3].contains(left.status) {
                app.windingDown(id)
                return
            }
            app.doneEnding(id)
        }
    }

    func dismiss() { finish() }

    /// The game is the other device's now. It is left alone until the player asks for it back,
    /// or the two would take it from each other in turn.
    private func taken() {
        guard let phase, !isEnded(phase) else { return }
        trace?.record(.failed, TraceFields(note: "taken over"))
        recordStream(endedBy: "taken over", message: nil)
        stopEngine()
        menuOpen = false
        takenOver = true
        self.phase = .ended("Playing here takes it back from there.", error: true)
        Task { await app.refreshSessions() }
    }

    /// The rig need not say that another device has taken the game: the pictures simply stop. The
    /// server knows. When it can be reached from here and has the game running, this Apple TV's
    /// connection is fine and the pictures are going somewhere else.
    private func askWhoPlays(packets: Int) {
        let now = ProcessInfo.processInfo.systemUptime
        if packets != packetsAt.count || packetsAt.at == 0 { packetsAt = (packets, now); return }
        guard phase == .live, !askingWhoPlays, now - packetsAt.at >= 12, let id = session?.id else { return }
        askingWhoPlays = true
        Task {
            // Without an answer it is this Apple TV's own connection that is down.
            let isAnswered = await app.refreshSessions()
            if isAnswered, phase == .live, session?.id == id, packetsAt.count == packets, let s = app.listedSession(id), (1...3).contains(s.status) { taken() }
            // Another look a little later, not one after the other.
            try? await Task.sleep(for: .seconds(3))
            askingWhoPlays = false
        }
    }

    /// `message` is what the screen says. `detail` is the exact cause, for the 4K log on the
    /// Debug page and the stream history, when it isn't fit for the screen. `fallback` is false
    /// where another way of asking couldn't help.
    private func end(_ message: String, error: Bool, detail: String? = nil, fallback: Bool = true) {
        if error, fallback, fallBack(detail ?? message) || restartSilentSession() { return }
        if error, trace?.events.last?.stage != .failed { trace?.record(.failed) }
        recordStream(endedBy: error ? "error" : "ended", message: detail ?? message)
        // A rig asked for just now that never sent its offer won't send one later. Give it
        // back, so it doesn't use up play time or block the next launch, and so Try Again
        // asks for a new rig instead of signing in to the same silent one. A session picked
        // up from elsewhere is left alone: a game may be running on it.
        if error, lastResume == nil, !claimed, !(trace?.has(.offer) ?? false), !(trace?.has(.nativePlay) ?? false), let s = session, let cm = cloud {
            session = nil
            // Until it is really gone a new launch is refused, so Try Again waits for it.
            endForSure(s.id, cm, [s.controlBase] + places().map(\.url))
        }
        stopEngine()
        menuOpen = false
        phase = .ended(message, error: error)
        Task { await app.refreshSessions() }
    }

    /// A session picked up from the list that never sent its offer, nor started natively, and
    /// never showed a picture here, can't be streamed: waiting for it again only hangs on
    /// "Waiting for the rig" again. End it and start the game fresh, once per launch.
    private func restartSilentSession() -> Bool {
        guard lastResume != nil, !everLive, !restartedSilent, !(trace?.has(.offer) ?? false),
              !(trace?.has(.nativePlay) ?? false),
              let g = game, let s = session, let cm = cloud else { return false }
        restartedSilent = true
        trace?.record(.failed, TraceFields(note: "picked-up session sent no offer, starting fresh"))
        settings.note4k("A running session sent no offer; it was ended and the game started fresh")
        stopEngine()
        session = nil
        pendingNote = "The running session didn\u{2019}t answer, so Kumori ended it and started the game again"
        phase = .starting("Starting the game again")
        job?.cancel()
        job = Task {
            await cm.stop(base: s.controlBase, id: s.id)
            try? await Task.sleep(nanoseconds: 2_000_000_000)
            if !Task.isCancelled { startFresh(g) }
        }
        return true
    }

    private func finish() {
        recordStream(endedBy: "left", message: nil)
        // The time left was counted down only while the stream played; without a fresh
        // number the game page would go back to the hours from before it. NVIDIA takes a
        // moment to book the session, so ask a little later.
        if everLive {
            Task { [app] in
                try? await Task.sleep(nanoseconds: 5_000_000_000)
                await app.refreshMembership()
                await app.refreshLibrary()
            }
        }
        stopSafetyTimer()
        belowTarget = nil
        liveStartedAt = nil
        warnedLeft = []
        menuOpen = false
        phase = nil
        session = nil
        game = nil
        lastResume = nil
        if stats.framesDecoded > 0 || stats.width > 0 { lastStats = stats }
        stats = StreamStats()
        route = .web
        routeFresh = false
        skipped = []
        pendingNote = nil
        liveSince = nil
        playingSince = nil
        lastLive = nil
        goneId = nil
        endMark = nil
        sessionEndsAt = nil
        sessionSince = nil
        framed = false
        filters.save()
        // Muting is for the game on screen. The next one starts with its sound on.
        if muted { muted = false }
        asked = nil
        claimed = false
        nativeMaxHeight = nil
        nativeWay = nil
        otherWayFrom = nil
        safeAttempt = false
        codecOverride = nil
        framesShown = 0
        everLive = false
        restartedSilent = false
    }

    /// What to say about controllers when the picture comes up: that there is none, or, the
    /// first time ever, how to get to Kumori's menu.
    private static func padNote() -> String? {
        let summary = PadSummary.of(ControllerCenter.current())
        // A pad relayed by Kumori Link is a full controller, though tvOS doesn't know it.
        if KumoriLink.shared.reports.isEmpty, let warning = PadNotice.atStart(summary) { return warning }
        let key = "kumori.menuHintShown"
        guard !UserDefaults.standard.bool(forKey: key) else { return nil }
        UserDefaults.standard.set(true, forKey: key)
        return "Hold Menu on your controller to open the Kumori menu"
    }

    /// The warning, the history's totals and the per-second samples.
    private func judge(_ s: StreamStats, now: Double) {
        // The first seconds after the picture comes up are uneven on every stream.
        let settled = (liveStartedAt.map { Date().timeIntervalSince($0) } ?? 0) > 4
        let reason = settled ? health.update(now: now, target: streamFps, shown: s.shownFps, decoded: s.decodedFps, refresh: s.refreshHz) : nil
        if reason != belowTarget { belowTarget = reason }
        // Signing in and loading run at any rate, so nothing is said in a game's first minutes.
        let playedFor = playingSince.map { Date().timeIntervalSince($0) } ?? 0
        if let reason, !settings.showStats, !lowNoticeShown, playedFor >= FrameHealth.quietSeconds, notice == nil, now - (health.lowSince ?? now) >= 10 {
            lowNoticeShown = true
            notice = FrameHealth.words(reason, target: streamFps, shown: s.shownFps, decoded: s.decodedFps, refresh: s.refreshHz)
        }
        tally.add(fps: s.fps, rtt: s.rttMs, mbps: s.bitrateMbps, low: reason != nil, interval: lastTallyAt.map { now - $0 } ?? 0)
        lastTallyAt = now
        StreamHistory.shared.sample(StatsSample(at: Date(), fps: s.fps, decodedFps: s.decodedFps, rttMs: s.rttMs,
                                                mbps: s.bitrateMbps, lossPct: s.lossPct, dropped: s.framesDroppedHere))
    }

    /// `again` when the stream is connected once more right away, so the TV keeps the mode it
    /// was put in rather than leaving it and coming back.
    private func stopEngine(again: Bool = false) {
        stopSafetyTimer()
        feedSample = nil
        HDMIMode.streamEnded(again: again)
        warnedHot = false
        watchdog?.cancel()
        if inputStats.ready || inputStats.sent > 0 { lastInput = inputStats }
        inputStats = InputStats()
        KumoriLink.shared.onReport = nil
        pads.stop()
        pads.send = nil
        pads.sendMouse = nil
        engine?.close()
        engine = nil
        video = nil
        if let n = native {
            native = nil
            nativeClosing = n.close()
            nativeClosedAt = nil
            if let closing = nativeClosing {
                // Leaving with the Home button suspended the app before the rig was told, and
                // it held the seat until it noticed by itself.
                let grant = BackgroundGrant(name: "Close stream")
                Task { [weak self] in
                    await closing.value
                    grant.finish()
                    guard let self, self.nativeClosing == closing else { return }
                    self.nativeClosedAt = ProcessInfo.processInfo.systemUptime
                }
            }
            screen?.onFirst = nil
            screen?.reset()
        }
    }
}

/// Background time from tvOS for work that must not stop when the app leaves the screen,
/// handed back when the work is done or when the time runs out.
@MainActor
private final class BackgroundGrant {
    private var id = UIBackgroundTaskIdentifier.invalid

    init(name: String) {
        id = UIApplication.shared.beginBackgroundTask(withName: name) { [weak self] in
            MainActor.assumeIsolated { self?.finish() }
        }
    }

    func finish() {
        guard id != .invalid else { return }
        UIApplication.shared.endBackgroundTask(id)
        id = .invalid
    }
}

#if DEBUG
/// Puts the player in a given state for the fixture harness. Nothing connects.
extension Player {
    func applyFixture(phase: Phase?, game: Game?, stats: StreamStats = StreamStats(),
                      menuOpen: Bool = false, notice: String? = nil, liveFor: TimeInterval? = nil,
                      lastStats: StreamStats? = nil, lastInput: InputStats? = nil, sampleDlss: [DlssLine] = [], takenOver: Bool = false,
                      resumed: ActiveSession? = nil, idleLeft: Double? = nil) {
        self.lastStats = lastStats
        self.lastInput = lastInput
        self.phase = phase
        self.game = game
        self.stats = stats
        self.menuOpen = menuOpen
        self.notice = notice
        liveSince = liveFor.map { Date().addingTimeInterval(-$0) }
        lastResume = resumed
        self.idleLeft = idleLeft
        sessionSince = liveSince
        sampleGpu = "4080h / L40S"
        dlss = sampleDlss
        self.takenOver = takenOver
        filters.edit { $0 = FilterBook() }
    }
}
#endif
