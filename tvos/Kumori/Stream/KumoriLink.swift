import Foundation
import Network
import os

/// Controllers from an Android box running Kumori Link, over the home network. tvOS refuses
/// some pads (the 8BitDo Ultimate 2C) that Android reads fine, so the box reads them and sends
/// every change here. Protocol: docs/kumori-link-protocol.md.
///
/// Networking runs on its own queue. Pad reports reach `onReport` on the main queue, where
/// Gamepads takes them like any other controller. The published values are for Settings and
/// change at most a few times a second.
@MainActor
final class KumoriLink: ObservableObject {
    static let shared = KumoriLink()

    struct Box: Identifiable, Hashable {
        let name: String
        var id: String { name }
    }

    enum Status: Equatable {
        case off
        case connecting
        case connected
        case lost
    }

    /// Boxes found on the network while Settings looks for them.
    @Published private(set) var found: [Box] = []
    @Published private(set) var searching = false
    /// The box Kumori takes input from, kept across launches.
    @Published private(set) var box: Box?
    @Published private(set) var status = Status.off
    @Published private(set) var roundTripMs: Double?
    @Published private(set) var controllers = 0
    /// Packets heard since launch. Not published: it changes with every one of them, and each
    /// screen that watches the link was redrawn for it twice a second.
    private(set) var received = 0
    @Published private(set) var lastSender: String?
    @Published private(set) var boxModel: String?
    @Published private(set) var boxVersion: String?

    /// Called on the main queue with each remote controller's state, by the box's slot. Nil
    /// means that controller left.
    var onReport: ((_ slot: Int, _ report: PadReport?) -> Void)?

    /// True while a game has the controllers. Otherwise the first relayed controller drives
    /// Kumori's own screens.
    var gameOwnsInput: () -> Bool = { false }

    /// The latest state of each remote controller, for the input test and for a stream that
    /// starts while they are already connected.
    private(set) var reports: [Int: PadReport] = [:]

    private static let log = Logger(subsystem: "app.kumori.tv", category: "link")
    private static let type = "_kumorilink._udp"
    private static let saved = "kumoriLink.box"

    private let queue = DispatchQueue(label: "app.kumori.link", qos: .userInteractive)
    private var browser: NWBrowser?
    /// Settings is looking for boxes. A browser that fails is started again while it is.
    private var looking = false
    private var connection: NWConnection?
    /// When `connection` was made, and whether it stopped receiving.
    private var opened = Date.distantPast
    private var deaf = false
    private var hello: Timer?
    private var publish: Timer?
    /// Tells this Apple TV's turn with the box from another's. The box won't give itself back to
    /// a turn that another Apple TV ended, so choosing a box starts a new one.
    private var session = UInt32.random(in: 1...UInt32.max)
    private var lastHeard = Date.distantPast
    private var fresh = LinkFreshness()
    private var presses = LinkPresses()
    /// Each controller as its newest packet has it. `reports` is behind it by a few milliseconds
    /// while lost button presses are made up for.
    private var latest: [Int: PadReport] = [:]
    /// The slots catching up, each with a number that tells one run from the next.
    private var catchingUp: [Int: Int] = [:]
    private var run = 0
    private var pingId: UInt32 = 0
    private var pings: [UInt32: UInt64] = [:]

    private init() {
        if let name = UserDefaults.standard.string(forKey: Self.saved) {
            box = Box(name: name)
            connect()
        }
    }

    // MARK: Finding boxes

    func search() {
        looking = true
        guard browser == nil else { return }
        let b = NWBrowser(for: .bonjour(type: Self.type, domain: nil), using: .udp)
        b.browseResultsChangedHandler = { [weak self, weak b] results, _ in
            let names = results.compactMap { r -> String? in
                if case let .service(name, _, _, _) = r.endpoint { return name }
                return nil
            }
            // A box reached over two networks is still one box.
            let boxes = Set(names).sorted().map(Box.init)
            Task { @MainActor in
                guard let self, self.browser === b, self.found != boxes else { return }
                self.found = boxes
            }
        }
        b.stateUpdateHandler = { [weak self, weak b] state in
            Self.log.notice("browser: \(String(describing: state), privacy: .public)")
            guard case .failed = state else { return }
            Task { @MainActor in
                guard let self, self.browser === b else { return }
                self.browser?.cancel()
                self.browser = nil
                try? await Task.sleep(for: .seconds(2))
                if self.looking { self.search() }
            }
        }
        b.start(queue: queue)
        browser = b
        searching = true
    }

    func stopSearch() {
        looking = false
        browser?.cancel()
        browser = nil
        searching = false
        // The next search starts from nothing: a box listed now may be off by then.
        found = []
    }

    func choose(_ b: Box) {
        UserDefaults.standard.set(b.name, forKey: Self.saved)
        box = b
        session = UInt32.random(in: 1...UInt32.max)
        connect()
    }

    func forget() {
        UserDefaults.standard.removeObject(forKey: Self.saved)
        disconnect()
        box = nil
        status = .off
    }

    // MARK: Session

    private func connect() {
        disconnect()
        guard box != nil else { return }
        boxModel = nil
        boxVersion = nil
        status = .connecting
        open()
        // In the common modes, so the box keeps hearing from Kumori while a list is scrolled.
        let beat = Timer(timeInterval: 1, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.tick() }
        }
        RunLoop.main.add(beat, forMode: .common)
        hello = beat
        // This one lets go of a controller that went quiet, so it can't wait for a scroll either.
        let counters = Timer(timeInterval: 0.5, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.publishCounters() }
        }
        RunLoop.main.add(counters, forMode: .common)
        publish = counters
    }

    /// Opens a connection to the box, in place of the one there was. The status is left alone:
    /// it changes when the box is heard, or hasn't been for a while.
    private func open() {
        guard let box else { return }
        connection?.cancel()
        let params = NWParameters.udp
        // The interactive voice class gets the fastest queue on Wi-Fi.
        params.serviceClass = .interactiveVoice
        if let ip = params.defaultProtocolStack.internetProtocol as? NWProtocolIP.Options { ip.version = .v4 }
        let c = NWConnection(to: .service(name: box.name, type: Self.type, domain: "local.", interface: nil), using: params)
        c.stateUpdateHandler = { [weak self, weak c] state in
            Self.log.notice("connection: \(Self.word(state), privacy: .public)")
            guard case .ready = state else { return }
            Task { @MainActor in
                guard let self, self.connection === c else { return }
                self.sendHello()
            }
        }
        connection = c
        opened = Date()
        deaf = false
        c.start(queue: queue)
        receive(c)
    }

    /// A connection's state for the log, without the addresses an error can carry.
    private nonisolated static func word(_ state: NWConnection.State) -> String {
        switch state {
        case .setup: return "setup"
        case .waiting: return "waiting"
        case .preparing: return "preparing"
        case .ready: return "ready"
        case .failed: return "failed"
        case .cancelled: return "cancelled"
        @unknown default: return "unknown"
        }
    }

    private func disconnect() {
        hello?.invalidate()
        hello = nil
        publish?.invalidate()
        publish = nil
        if let c = connection {
            if case .ready = c.state { c.send(content: Self.packet(6), completion: .idempotent) }
            c.cancel()
        }
        connection = nil
        dropAll()
        pings = [:]
        roundTripMs = nil
    }

    private func tick() {
        guard let c = connection else { return }
        let now = Date()
        let quiet = now.timeIntervalSince(max(lastHeard, opened))
        if status == .connected && quiet > 3 {
            status = .lost
            // The box went quiet: nobody should be left holding a button.
            dropAll()
        } else if status == .connecting && quiet > 5 {
            status = .lost
        }
        var failed = deaf
        if case .failed = c.state { failed = true }
        // A box that was restarted can come back at another address, and a connection that ran
        // into an error hears nothing again. Neither mends by itself, so start a new one.
        if quiet > 8 || (failed && now.timeIntervalSince(opened) > 2) {
            open()
            return
        }
        // Anything sent before then waits in line, and reached the box all at once.
        guard case .ready = c.state else { return }
        sendHello()
        ping()
    }

    private func sendHello() {
        var p = Self.packet(1)
        p.le(session)
        let name = Data("Apple TV".utf8)
        p.le(UInt16(name.count))
        p.append(name)
        connection?.send(content: p, completion: .idempotent)
    }

    private func ping() {
        pingId &+= 1
        let now = DispatchTime.now().uptimeNanoseconds
        pings[pingId] = now
        if pings.count > 10, let oldest = pings.keys.min() { pings[oldest] = nil }
        var p = Self.packet(4)
        p.le(pingId)
        p.le(now / 1000)
        connection?.send(content: p, completion: .idempotent)
    }

    /// Runs the motors of the box's controller in `slot`: `low` is the heavy left motor and
    /// `high` the light right one, 0...255, for `milliseconds`. Zero and zero stops them.
    func rumble(slot: Int, low: Int, high: Int, milliseconds: Int) {
        guard status == .connected, let connection, (0...3).contains(slot) else { return }
        var p = Self.packet(7)
        p.append(UInt8(slot))
        p.append(UInt8(clamping: low))
        p.append(UInt8(clamping: high))
        p.append(0)
        p.le(UInt16(clamping: milliseconds))
        connection.send(content: p, completion: .idempotent)
    }

    private func publishCounters() {
        checkQuiet()
        if controllers != reports.count { controllers = reports.count }
    }

    /// A relayed controller whose packets stopped coming is let go at once, and dropped after
    /// a while: its "left" packet is sent only once and can be lost, and the box's pings keep
    /// the connection looking alive, so nothing else would ever release it.
    private func checkQuiet() {
        let now = ProcessInfo.processInfo.systemUptime
        for slot in fresh.gone(at: now) where reports[slot] != nil {
            Self.log.notice("controller \(slot) went quiet, dropped")
            drop(slot)
        }
        for slot in fresh.stale(at: now) where reports[slot] != nil && reports[slot] != .neutral {
            Self.log.notice("controller \(slot) went quiet, let go")
            catchingUp[slot] = nil
            presses.release(slot)
            latest[slot] = .neutral
            reports[slot] = .neutral
            onReport?(slot, .neutral)
            navigate(slot, .neutral, before: .neutral)
        }
    }

    /// One relayed controller left. If it was the one moving around Kumori's screens, a
    /// direction it held stops repeating: no later report from it will say so.
    private func drop(_ slot: Int) {
        let wasLead = slot == reports.keys.min()
        fresh.forget(slot)
        presses.forget(slot)
        latest[slot] = nil
        catchingUp[slot] = nil
        guard reports.removeValue(forKey: slot) != nil else { return }
        onReport?(slot, nil)
        guard wasLead else { return }
        // The next controller takes over the screens. What it already holds isn't a new press.
        if let next = reports.keys.min(), !gameOwnsInput() {
            LinkNavigator.shared.adopt(reports[next])
        } else {
            LinkNavigator.shared.reset()
        }
    }

    /// Every relayed controller left: the box said goodbye, went quiet or was replaced.
    private func dropAll() {
        for slot in reports.keys.sorted() { onReport?(slot, nil) }
        if !reports.isEmpty { LinkNavigator.shared.reset() }
        reports = [:]
        latest = [:]
        catchingUp = [:]
        presses.reset()
        fresh.reset()
        if controllers != 0 { controllers = 0 }
    }

    // MARK: Receiving

    private nonisolated func receive(_ c: NWConnection) {
        c.receiveMessage { [weak self] data, _, _, error in
            if let data, data.count >= 4 {
                let arrived = DispatchTime.now().uptimeNanoseconds
                Task { @MainActor in self?.handle(data, from: c, arrived: arrived) }
            }
            if error == nil {
                self?.receive(c)
            } else {
                Task { @MainActor in if let self, self.connection === c { self.deaf = true } }
            }
        }
    }

    private func handle(_ d: Data, from c: NWConnection, arrived: UInt64) {
        guard connection === c else { return }
        let b = [UInt8](d)
        // A stray datagram shorter than the header must not be read past its end.
        guard b.count >= 4, b[0] == 0x4B, b[1] == 0x4C, b[2] == 1 else { return }
        lastHeard = Date()
        received += 1
        if status != .connected {
            status = .connected
            // The delay from before it was lost says nothing about now.
            roundTripMs = nil
            pings = [:]
            if case let .hostPort(host, _)? = c.currentPath?.remoteEndpoint { lastSender = "\(host)" }
            Self.log.notice("box connected")
        }
        var r = Reader(b, at: 4)
        switch b[3] {
        case 2: // INFO
            _ = r.u32(); _ = r.u8(); _ = r.u16()
            let model = r.string(), version = r.string()
            if boxModel != model { boxModel = model }
            if boxVersion != version { boxVersion = version }
        case 3: // STATE
            guard b.count >= 32 else { return }
            let seq = r.u32()
            _ = r.u64()
            let slot = Int(r.u8() & 3)
            let mask = Int(r.u8())
            let flags = r.u8()
            _ = r.u8()
            // Packets can arrive out of order. Older news is dropped.
            let verdict = fresh.receive(slot: slot, seq: seq, at: ProcessInfo.processInfo.systemUptime)
            guard verdict.take else { return }
            LinkNavigator.shared.heard()
            // The newest packet's mask lists every controller still on the box: one missing
            // from it left, even if its own "left" packet was lost.
            if verdict.newest {
                for other in reports.keys.sorted() where other != slot && mask & (1 << other) == 0 { drop(other) }
            }
            if flags & 2 != 0 {
                drop(slot)
                return
            }
            let buttons = Int(r.u16()); let lt = Int(r.u8()); let rt = Int(r.u8())
            let lxRaw = Int(r.i16()); let lyRaw = Int(r.i16()); let rxRaw = Int(r.i16()); let ryRaw = Int(r.i16())
            // A radial dead zone on top of whatever the box already trims, so a relayed stick's
            // drift doesn't scroll Kumori's menus or move the game's camera on its own.
            let left = PadQuantize.deadzone(x: lxRaw, y: lyRaw)
            let right = PadQuantize.deadzone(x: rxRaw, y: ryRaw)
            let report = PadReport(
                buttons: buttons, lt: lt, rt: rt,
                lx: left.x, ly: left.y, rx: right.x, ry: right.y
            )
            latest[slot] = report
            if presses.take(slot: slot, buttons: buttons, change: LinkPresses.Change(packet: b)), catchingUp[slot] == nil {
                run += 1
                catchingUp[slot] = run
                step(slot, run)
            }
            give(slot)
        case 4: // PING: echo it
            var p = Self.packet(5)
            p.append(contentsOf: b[4...])
            c.send(content: p, completion: .idempotent)
        case 5: // PONG
            let id = r.u32()
            if let sent = pings.removeValue(forKey: id), arrived >= sent {
                let ms = Double(arrived - sent) / 1_000_000
                roundTripMs = roundTripMs.map { $0 * 0.7 + ms * 0.3 } ?? ms
            }
        case 6: // BYE
            status = .lost
            // A box that comes back counts its packets from 1 again.
            dropAll()
        default:
            break
        }
    }

    /// Hands on a controller as it is now, with the buttons whose turn it is: a press that was
    /// lost on the way comes first, and sticks and triggers wait for none of it.
    private func give(_ slot: Int) {
        guard var report = latest[slot] else { return }
        report.buttons = presses.shown(slot: slot) ?? report.buttons
        if reports[slot] == report { return }
        // What was held before this report. When this very report opened the menu, all of
        // it belongs to that press.
        let owned = gameOwnsInput()
        let before = owned ? report : reports[slot] ?? report
        reports[slot] = report
        onReport?(slot, report)
        navigate(slot, report, before: before)
    }

    private func step(_ slot: Int, _ mine: Int) {
        DispatchQueue.main.asyncAfter(deadline: .now() + LinkPresses.hold) { [weak self] in
            MainActor.assumeIsolated {
                guard let self, self.catchingUp[slot] == mine else { return }
                if self.presses.next(slot: slot) { self.step(slot, mine) } else { self.catchingUp[slot] = nil }
                self.give(slot)
            }
        }
    }

    /// The lowest relayed controller moves around Kumori's screens when no game has it.
    private func navigate(_ slot: Int, _ report: PadReport, before: PadReport) {
        if gameOwnsInput() {
            LinkNavigator.shared.reset()
            gameHadInput = true
            return
        }
        guard slot == (reports.keys.min() ?? slot) else { return }
        // The game just let go (the menu opened): the buttons still held from the menu combo
        // must not select or go back the moment the menu is up. A button pressed since then
        // counts: the first press after a stream ended used to do nothing.
        if gameHadInput {
            gameHadInput = false
            LinkNavigator.shared.adopt(before)
        }
        LinkNavigator.shared.handle(report)
    }
    private var gameHadInput = false

    #if DEBUG
    /// A box that is only pretended, for the fixture screens.
    func applyFixture(_ name: String?, status: Status = .connected, roundTripMs: Double? = nil, pads: [Int: PadReport] = [:]) {
        disconnect()
        box = name.map(Box.init)
        self.status = name == nil ? .off : status
        self.roundTripMs = roundTripMs
        boxModel = name
        reports = pads
        controllers = pads.count
    }
    #endif

    // MARK: Wire format

    private static func packet(_ type: UInt8) -> Data { Data([0x4B, 0x4C, 1, type]) }

    private struct Reader {
        let b: [UInt8]
        var i: Int
        init(_ b: [UInt8], at i: Int) { self.b = b; self.i = i }
        mutating func u8() -> UInt8 { guard i < b.count else { return 0 }; defer { i += 1 }; return b[i] }
        mutating func u16() -> UInt16 { UInt16(u8()) | UInt16(u8()) << 8 }
        mutating func i16() -> Int16 { Int16(bitPattern: u16()) }
        mutating func u32() -> UInt32 { UInt32(u16()) | UInt32(u16()) << 16 }
        mutating func u64() -> UInt64 { UInt64(u32()) | UInt64(u32()) << 32 }
        mutating func string() -> String? {
            let n = Int(u16())
            guard n > 0, i + n <= b.count else { return nil }
            defer { i += n }
            return String(decoding: b[i..<(i + n)], as: UTF8.self)
        }
    }
}

private extension Data {
    mutating func le<T: FixedWidthInteger>(_ v: T) { Swift.withUnsafeBytes(of: v.littleEndian) { append(contentsOf: $0) } }
}
