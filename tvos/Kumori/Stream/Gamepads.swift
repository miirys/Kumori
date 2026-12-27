import Foundation
import GameController
import os

/// Reads controllers and the Siri Remote while a stream runs and turns them into the reports
/// the rig expects. The decisions themselves (slots, the Menu gesture, held buttons) live in
/// PadLogic.swift, where they are tested without a controller.
///
/// Everything here runs on the main queue: GameController calls its handlers there, and the
/// timers are main run loop timers.
final class Gamepads {
    /// Called with every report while a stream is running.
    var send: ((_ slot: Int, _ connected: Int, _ buttons: Int, _ lt: Int, _ rt: Int, _ lx: Int, _ ly: Int, _ rx: Int, _ ry: Int) -> Void)?

    /// Called with pointer movement, wheel and button changes while mouse mode is on.
    var sendMouse: ((_ dx: Int, _ dy: Int, _ wheel: Int, _ buttons: [(button: Int, pressed: Bool)]) -> Void)?

    /// Mouse mode: the first controller drives the PC's pointer instead of a gamepad, for
    /// launchers and menus that only take a mouse. Clicking both sticks in switches it.
    private(set) var pointerOn = false
    /// Pointer speed as a multiple of the default. The player sets it from Settings; it takes
    /// effect on the next pointer step, so a change applies without leaving mouse mode.
    var mouseSensitivity: Double = 1
    /// How strongly the motors run, from 0 to 1, whatever the game asks for.
    var vibration: Double = 1 {
        didSet { if vibration <= 0, oldValue > 0 { stopRumble() } }
    }
    /// The share of a stick's travel around its middle that the game doesn't see.
    var deadZone = PadQuantize.stickDeadZone
    private var pointer = PointerMode()
    private var pointerTimer: Timer?
    private var pointerLast: TimeInterval = 0
    private var chords: [ObjectIdentifier: ChordToggle] = [:]

    /// Called when the player asks for the in-stream menu: Menu held on a controller, or the
    /// Back button on the Siri Remote.
    var onMenu: (() -> Void)?

    /// Called with a short line when a controller comes or goes during a stream.
    var onChange: ((String) -> Void)?

    /// Called when someone really uses a controller: a button, a trigger or a stick moved
    /// past a small margin. Also while Kumori's menu is open. Drives the idle timer.
    var onActivity: (() -> Void)?

    /// Called with -1 or 1 when a shoulder button is pressed while Kumori's menu is open: the
    /// menu's page before or after this one.
    var onTurn: ((Int) -> Void)?
    private var shoulders: [ObjectIdentifier: Int] = [:]

    private func turn(_ id: ObjectIdentifier, _ buttons: Int) {
        let now = buttons & (InputEncoder.leftBumper | InputEncoder.rightBumper)
        // A shoulder still held from the game says nothing until it has been let go.
        let pressed = now & ~(shoulders[id] ?? now)
        shoulders[id] = now
        if pressed & InputEncoder.leftBumper != 0 { onTurn?(-1) } else if pressed & InputEncoder.rightBumper != 0 { onTurn?(1) }
    }
    private var activity: [ObjectIdentifier: ActivityGate] = [:]

    private func noteActivity(_ id: ObjectIdentifier, _ r: PadReport?) {
        guard let r else { return }
        if activity[id, default: ActivityGate()].moved(r) { onActivity?() }
    }

    /// While Kumori's own menu is open the game sees every controller at rest. When the game
    /// gets control back, buttons still held from the menu stay hidden from it until let go.
    var paused = false {
        didSet {
            if oldValue && !paused { holdBackHeldButtons() }
            if paused { releasePointerButtons(); stopRumble(); shoulders = [:] }
            reportAll()
        }
    }

    /// Seconds on a monotonic clock. Replaced in tests.
    var clock: () -> TimeInterval = { ProcessInfo.processInfo.systemUptime }

    private(set) var running = false
    private var slots = SlotTable<ObjectIdentifier>()
    private var gestures: [ObjectIdentifier: MenuGesture] = [:]
    private var filters: [ObjectIdentifier: HeldButtonFilter] = [:]
    private var holdTimers: [ObjectIdentifier: Timer] = [:]
    private var pulseTimers: [ObjectIdentifier: Timer] = [:]
    private var observers: [NSObjectProtocol] = []
    private var keepAlive: Timer?
    /// Every controller this object put a handler on, so `stop()` can take them all off, even
    /// from a controller that has since left `GCController.controllers()`.
    private let hooked = NSHashTable<GCController>.weakObjects()
    /// The Siri Remote's own setting, put back on `stop()`.
    private var absoluteBefore: [ObjectIdentifier: Bool] = [:]
    /// Controllers relayed by Kumori Link, by the box's slot. Each has an object of its own so
    /// it shares the slot table, the Menu gesture and the held-button filter with local pads.
    private final class RemotePad {}
    private var remotes: [Int: RemotePad] = [:]
    private var remoteReports: [ObjectIdentifier: PadReport] = [:]
    private var remoteMenuDown: [ObjectIdentifier: Bool] = [:]
    /// The motors of each local controller the game has rumbled.
    private var rumblers: [ObjectIdentifier: PadRumble] = [:]
    /// Box slots whose motors the game has running, so they can be stopped with the stream.
    private var remoteRumbling: Set<Int> = []

    /// Sends rumble to a controller relayed by Kumori Link: box slot, heavy and light motor
    /// 0...255, milliseconds. Set by the player, which reaches the box.
    var rumbleRemote: ((_ boxSlot: Int, _ low: Int, _ high: Int, _ milliseconds: Int) -> Void)?

    /// Bumped on every start and stop. A timer from an earlier stream sees a different number
    /// and does nothing.
    private var generation = 0

    private static let log = Logger(subsystem: "app.kumori.tv", category: "controller")

    /// True when at least one full game controller is connected.
    static var hasGameController: Bool { GCController.controllers().contains { $0.extendedGamepad != nil } }

    func start() {
        guard !running else { return }
        running = true
        generation += 1
        let center = NotificationCenter.default
        // Listen before looking, so a controller that connects in between is not missed.
        observers = [
            center.addObserver(forName: .GCControllerDidConnect, object: nil, queue: .main) { [weak self] note in
                self?.arrived(note.object as? GCController)
            },
            center.addObserver(forName: .GCControllerDidDisconnect, object: nil, queue: .main) { [weak self] note in
                self?.gone(note.object as? GCController)
            },
        ]
        for c in GCController.controllers() { Self.log.info("present: \(Self.describe(c), privacy: .public)") }
        refresh(announce: false)
        // A controller at rest reports nothing, so say it is still there now and then.
        keepAlive = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in self?.reportAll() }
    }

    /// Ends the stream's hold on the controllers. The game is told every player let go, while
    /// `send` can still reach it, then every handler and timer this object set is removed.
    func stop() {
        guard running else { return }
        let mask = slots.mask
        for slot in slots.slots.values.sorted() { send?(slot, mask, 0, 0, 0, 0, 0, 0, 0) }
        setPointer(false, announce: false)
        chords = [:]
        stopRumble()
        for r in rumblers.values { r.close() }
        rumblers = [:]

        running = false
        generation += 1
        for o in observers { NotificationCenter.default.removeObserver(o) }
        observers = []
        keepAlive?.invalidate()
        keepAlive = nil
        (Array(holdTimers.values) + Array(pulseTimers.values)).forEach { $0.invalidate() }
        holdTimers = [:]
        pulseTimers = [:]
        for c in hooked.allObjects { unhook(c) }
        hooked.removeAllObjects()
        absoluteBefore = [:]
        gestures = [:]
        filters = [:]
        remotes = [:]
        remoteReports = [:]
        remoteMenuDown = [:]
        activity = [:]
        shoulders = [:]
        slots.removeAll()
        paused = false
    }

    /// Sends every controller's current state now. Called when the server says hello on the
    /// input channel, so a stick already held reaches the game without waiting for it to move.
    func reportAll() {
        guard running else { return }
        for c in GCController.controllers() where slots.slot(for: ObjectIdentifier(c)) != nil { report(c) }
        for id in remoteReports.keys where slots.slot(for: id) != nil { reportRemote(id) }
    }

    // MARK: Rumble

    /// The game's rumble for the player in `slot`: the heavy (`low`) and light (`high`) motor,
    /// each 0...1, held for `seconds` unless another rumble comes first. Nothing rumbles while
    /// Kumori's menu is open.
    func rumble(slot: Int, low: Double, high: Double, seconds: Double) {
        guard !paused else { return }
        run(slot: slot, low: low * vibration, high: high * vibration, seconds: seconds)
    }

    /// A short rumble on player 1's controller as strong as it is set now, to feel the choice.
    func sampleRumble() { run(slot: slots.slots.values.min() ?? 0, low: 0.8 * vibration, high: 0.8 * vibration, seconds: 0.25) }

    private func run(slot: Int, low: Double, high: Double, seconds: Double) {
        guard running, let id = slots.slots.first(where: { $0.value == slot })?.key else { return }
        if let boxSlot = remotes.first(where: { ObjectIdentifier($0.value) == id })?.key {
            let on = low > 0 || high > 0
            if on { remoteRumbling.insert(boxSlot) } else { remoteRumbling.remove(boxSlot) }
            rumbleRemote?(boxSlot, Int((low * 255).rounded()), Int((high * 255).rounded()), Int((seconds * 1000).rounded()))
            return
        }
        guard let c = GCController.controllers().first(where: { ObjectIdentifier($0) == id }) else { return }
        if rumblers[id] == nil {
            guard low > 0 || high > 0, let haptics = c.haptics, let r = PadRumble(haptics) else { return }
            rumblers[id] = r
        }
        rumblers[id]?.set(low: low, high: high, seconds: seconds)
    }

    /// Stops every motor the game started, on local pads and on Kumori Link.
    private func stopRumble() {
        for r in rumblers.values { r.stop() }
        for boxSlot in remoteRumbling.sorted() { rumbleRemote?(boxSlot, 0, 0, 0) }
        remoteRumbling = []
    }

    // MARK: Arrivals and departures

    private func arrived(_ c: GCController?) {
        if let c { Self.log.info("connected: \(Self.describe(c), privacy: .public)") }
        refresh(announce: true)
    }

    /// A controller left. The game is told its slot is at rest and empty, and the other
    /// players keep their numbers.
    private func gone(_ c: GCController?) {
        if let c {
            let id = ObjectIdentifier(c)
            Self.log.info("disconnected: \(Self.describe(c), privacy: .public)")
            forgetGesture(id)
            filters[id] = nil
            chords[id] = nil
            if let slot = slots.release(id) {
                send?(slot, slots.mask, 0, 0, 0, 0, 0, 0, 0)
                if pointerOn && pointerPad == nil { setPointer(false, announce: true) }
                if c.extendedGamepad != nil { onChange?(PadNotice.disconnected(Self.name(c))) }
            }
            unhook(c)
            hooked.remove(c)
            rumblers.removeValue(forKey: id)?.close()
        }
        refresh(announce: false)
    }

    /// Real controllers take the player slots. The Siri Remote only plays when there is no
    /// controller, so a remote lying on the sofa can't press buttons in the game.
    private func refresh(announce: Bool) {
        let all = GCController.controllers()
        let pads = all.filter { $0.extendedGamepad != nil }
        // Keep the slot of every controller that is still here. Forget the ones that left.
        let present = Set(all.map { ObjectIdentifier($0) })
        for (id, _) in slots.slots where !present.contains(id) && remoteReports[id] == nil {
            forgetGesture(id)
            filters[id] = nil
            if let slot = slots.release(id) { send?(slot, slots.mask, 0, 0, 0, 0, 0, 0, 0) }
        }
        if !pads.isEmpty || !remotes.isEmpty {
            // A controller arrived: the remote hands over its slot.
            for c in all where c.extendedGamepad == nil {
                if let slot = slots.release(ObjectIdentifier(c)) { send?(slot, slots.mask, 0, 0, 0, 0, 0, 0, 0) }
            }
        }
        for c in pads {
            let id = ObjectIdentifier(c)
            let isNew = slots.slot(for: id) == nil
            guard let slot = slots.assign(id) else {
                Self.log.notice("no free slot for \(Self.describe(c), privacy: .public)")
                continue
            }
            if isNew {
                Self.log.info("slot \(slot): \(Self.describe(c), privacy: .public)")
                if announce { onChange?(PadNotice.connected(Self.name(c), slot: slot)) }
            }
            hooked.add(c)
            c.extendedGamepad?.valueChangedHandler = { [weak self, weak c] _, _ in
                if let c { self?.report(c) }
            }
            c.extendedGamepad?.buttonMenu.pressedChangedHandler = { [weak self, weak c] _, _, pressed in
                if let c { self?.menu(ObjectIdentifier(c), pressed) { [weak self, weak c] in if let c { self?.report(c) } } }
            }
        }
        // Relayed controllers, the ones that found all four slots taken included: one of those
        // plays as soon as somebody leaves.
        for (boxSlot, pad) in remotes.sorted(by: { $0.key < $1.key }) where slots.slot(for: ObjectIdentifier(pad)) == nil {
            guard let slot = slots.assign(ObjectIdentifier(pad)) else {
                Self.log.notice("no free slot for Kumori Link pad \(boxSlot)")
                continue
            }
            Self.log.notice("slot \(slot): Kumori Link pad \(boxSlot)")
            onChange?(PadNotice.connected("Kumori Link", slot: slot))
        }
        for c in all where c.extendedGamepad == nil {
            guard let micro = c.microGamepad else { continue }
            let id = ObjectIdentifier(c)
            hooked.add(c)
            if absoluteBefore[id] == nil { absoluteBefore[id] = micro.reportsAbsoluteDpadValues }
            // Absolute values say where on the clickpad the thumb is, which is what tells a
            // click on the ring's edge (a direction) from a click in the middle (A).
            micro.reportsAbsoluteDpadValues = true
            micro.buttonMenu.pressedChangedHandler = { [weak self] _, _, pressed in
                if pressed { self?.onMenu?() }
            }
            if pads.isEmpty && remotes.isEmpty {
                slots.assign(id)
                micro.valueChangedHandler = { [weak self, weak c] _, _ in
                    if let c { self?.report(c) }
                }
            } else {
                micro.valueChangedHandler = nil
            }
        }
        reportAll()
    }

    private func unhook(_ c: GCController) {
        if let g = c.extendedGamepad {
            g.valueChangedHandler = nil
            g.buttonMenu.pressedChangedHandler = nil
        }
        if let m = c.microGamepad {
            m.valueChangedHandler = nil
            m.buttonMenu.pressedChangedHandler = nil
            if let before = absoluteBefore[ObjectIdentifier(c)] { m.reportsAbsoluteDpadValues = before }
        }
    }

    // MARK: Menu

    /// Menu is the game's Start button, but only as a short tap. Held a little longer, it
    /// opens Kumori's menu instead and the game never sees it.
    /// `again` sends that controller's state once more, with Start held or let go.
    private func menu(_ id: ObjectIdentifier, _ pressed: Bool, again: @escaping () -> Void) {
        guard running else { return }
        var g = gestures[id] ?? MenuGesture()
        holdTimers.removeValue(forKey: id)?.invalidate()
        let gen = generation
        if pressed {
            // A short press reaches the game as Start, and the idle warning says any button does.
            onActivity?()
            g.press(at: clock(), paused: paused)
            holdTimers[id] = Timer.scheduledTimer(withTimeInterval: MenuGesture.hold, repeats: false) { [weak self] _ in
                guard let self, self.generation == gen, var g = self.gestures[id] else { return }
                self.holdTimers[id] = nil
                let outcome = g.tick(at: self.clock())
                self.gestures[id] = g
                if outcome == .openMenu { self.onMenu?() }
            }
            gestures[id] = g
            return
        }
        let outcome = g.release(at: clock(), paused: paused)
        gestures[id] = g
        switch outcome {
        case .nothing: break
        case .openMenu: onMenu?()
        case .tapStart:
            again()
            pulseTimers.removeValue(forKey: id)?.invalidate()
            pulseTimers[id] = Timer.scheduledTimer(withTimeInterval: MenuGesture.startPulse, repeats: false) { [weak self] _ in
                guard let self, self.generation == gen else { return }
                self.pulseTimers[id] = nil
                self.gestures[id]?.endStart()
                again()
            }
        }
    }

    private func forgetGesture(_ id: ObjectIdentifier) {
        holdTimers.removeValue(forKey: id)?.invalidate()
        pulseTimers.removeValue(forKey: id)?.invalidate()
        gestures[id] = nil
        activity[id] = nil
    }

    private func holdBackHeldButtons() {
        for c in GCController.controllers() {
            let id = ObjectIdentifier(c)
            guard slots.slot(for: id) != nil, let r = Self.read(c) else { continue }
            var f = filters[id] ?? HeldButtonFilter()
            f.resume(holding: r.buttons)
            filters[id] = f
        }
        for (id, r) in remoteReports where slots.slot(for: id) != nil {
            var f = filters[id] ?? HeldButtonFilter()
            f.resume(holding: r.buttons & ~InputEncoder.start)
            filters[id] = f
        }
    }

    // MARK: Kumori Link

    /// A controller relayed by Kumori Link changed, or left (nil). It takes a player slot like
    /// a local controller, Menu works the same way, and the Siri Remote stands aside for it.
    func remote(_ boxSlot: Int, _ report: PadReport?) {
        guard running else { return }
        guard let report else {
            guard let pad = remotes.removeValue(forKey: boxSlot) else { return }
            let id = ObjectIdentifier(pad)
            remoteReports[id] = nil
            remoteMenuDown[id] = nil
            remoteRumbling.remove(boxSlot)
            forgetGesture(id)
            filters[id] = nil
            chords[id] = nil
            if let slot = slots.release(id) {
                if pointerOn && pointerPad == nil { setPointer(false, announce: true) }
                Self.log.notice("Kumori Link pad \(boxSlot) left slot \(slot)")
                send?(slot, slots.mask, 0, 0, 0, 0, 0, 0, 0)
                onChange?(PadNotice.disconnected("Kumori Link"))
            }
            refresh(announce: false)
            return
        }
        let pad: RemotePad
        if let p = remotes[boxSlot] {
            pad = p
        } else {
            pad = RemotePad()
            remotes[boxSlot] = pad
            remoteReports[ObjectIdentifier(pad)] = report
            // The Siri Remote gives up its slot first, so the relayed pad is player 1.
            refresh(announce: false)
        }
        let id = ObjectIdentifier(pad)
        remoteReports[id] = report
        // All four players are taken. It waits for one to leave.
        guard slots.slot(for: id) != nil else { return }
        let menuDown = report.buttons & InputEncoder.start != 0
        if menuDown != (remoteMenuDown[id] ?? false) {
            remoteMenuDown[id] = menuDown
            menu(id, menuDown) { [weak self] in self?.reportRemote(id) }
        }
        reportRemote(id)
    }

    private func reportRemote(_ id: ObjectIdentifier) {
        guard running, let slot = slots.slot(for: id), let send, var r = remoteReports[id] else { return }
        noteActivity(id, r)
        let connected = slots.mask
        if paused {
            turn(id, r.buttons)
            send(slot, connected, 0, 0, 0, 0, 0, 0, 0)
            return
        }
        // The box trims its sticks as much as Kumori does by itself. More than that is done here.
        if deadZone > PadQuantize.stickDeadZone {
            (r.lx, r.ly) = PadQuantize.deadzone(x: r.lx, y: r.ly, inner: deadZone)
            (r.rx, r.ry) = PadQuantize.deadzone(x: r.rx, y: r.ry, inner: deadZone)
        }
        // Menu is a gesture, as on a local controller: the game sees Start only for a tap.
        r.buttons &= ~InputEncoder.start
        if gestures[id]?.startDown ?? false { r.buttons |= InputEncoder.start }
        var f = filters[id] ?? HeldButtonFilter()
        var chord = chords[id] ?? ChordToggle()
        if chord.update(r.buttons) {
            // Both sticks clicked: mouse mode, as on a local controller.
            f.resume(holding: r.buttons)
            chords[id] = chord
            filters[id] = f
            setPointer(!pointerOn, announce: true)
            send(slot, connected, 0, 0, 0, 0, 0, 0, 0)
            return
        }
        chords[id] = chord
        r.buttons = f.apply(r.buttons)
        filters[id] = f
        if pointerOn && slot == pointerSlot {
            send(slot, connected, 0, 0, 0, 0, 0, 0, 0)
            return
        }
        send(slot, connected, r.buttons, r.lt, r.rt, r.lx, r.ly, r.rx, r.ry)
    }

    // MARK: Reports

    private func report(_ c: GCController) {
        let id = ObjectIdentifier(c)
        guard running, let slot = slots.slot(for: id), let send else { return }
        noteActivity(id, Self.read(c))
        let connected = slots.mask
        if paused {
            if let r = Self.read(c) { turn(id, r.buttons) }
            send(slot, connected, 0, 0, 0, 0, 0, 0, 0)
            return
        }
        guard var r = Self.read(c, startDown: gestures[id]?.startDown ?? false, deadZone: deadZone) else { return }
        var f = filters[id] ?? HeldButtonFilter()
        if c.extendedGamepad != nil {
            var chord = chords[id] ?? ChordToggle()
            if chord.update(r.buttons) {
                // Neither the game nor the pointer sees the sticks that made the chord.
                f.resume(holding: r.buttons)
                chords[id] = chord
                filters[id] = f
                setPointer(!pointerOn, announce: true)
                send(slot, connected, 0, 0, 0, 0, 0, 0, 0)
                return
            }
            chords[id] = chord
        }
        r.buttons = f.apply(r.buttons)
        filters[id] = f
        if pointerOn && slot == pointerSlot {
            // The game sees this pad at rest; the pointer timer reads it instead.
            send(slot, connected, 0, 0, 0, 0, 0, 0, 0)
            return
        }
        send(slot, connected, r.buttons, r.lt, r.rt, r.lx, r.ly, r.rx, r.ry)
    }

    // MARK: Mouse mode

    /// The slot that drives the pointer: the lowest one held by a full controller, local or
    /// relayed by Kumori Link.
    private var pointerSlot: Int? {
        let local = GCController.controllers().filter { $0.extendedGamepad != nil }.map { ObjectIdentifier($0) }
        return (local + Array(remoteReports.keys)).compactMap { slots.slot(for: $0) }.min()
    }

    /// The pointer controller's identity and its current state.
    private var pointerPad: (id: ObjectIdentifier, report: PadReport)? {
        guard let s = pointerSlot else { return nil }
        if let c = GCController.controllers().first(where: { $0.extendedGamepad != nil && slots.slot(for: ObjectIdentifier($0)) == s }),
           let g = c.extendedGamepad {
            return (ObjectIdentifier(c), Self.read(g))
        }
        guard let (id, r) = remoteReports.first(where: { slots.slot(for: $0.key) == s }) else { return nil }
        var report = r
        report.buttons &= ~InputEncoder.start
        return (id, report)
    }

    private func setPointer(_ on: Bool, announce: Bool) {
        guard on != pointerOn else { return }
        if on && (!running || pointerPad == nil) { return }
        pointerOn = on
        pointerTimer?.invalidate()
        pointerTimer = nil
        if on {
            pointer = PointerMode()
            pointerLast = clock()
            let gen = generation
            pointerTimer = Timer.scheduledTimer(withTimeInterval: 1.0 / 60, repeats: true) { [weak self] _ in
                guard let self, self.generation == gen else { return }
                self.stepPointer()
            }
        } else {
            releasePointerButtons()
        }
        Self.log.info("mouse mode \(on ? "on" : "off", privacy: .public)")
        if announce { onChange?(on ? PadNotice.pointerOn : PadNotice.pointerOff) }
    }

    private func stepPointer() {
        let now = clock()
        let dt = now - pointerLast
        pointerLast = now
        guard pointerOn, !paused, let (id, report) = pointerPad else { return }
        var r = report
        var f = filters[id] ?? HeldButtonFilter()
        r.buttons = f.apply(r.buttons)
        filters[id] = f
        pointer.sensitivity = mouseSensitivity
        let s = pointer.step(r, dt: dt)
        if !s.isEmpty { emit(s) }
    }

    private func releasePointerButtons() {
        let s = pointer.releaseAll()
        if !s.isEmpty { emit(s) }
    }

    private func emit(_ s: PointerMode.Step) {
        sendMouse?(s.dx, s.dy, s.wheel, s.buttons.map { (button: $0.button, pressed: $0.pressed) })
    }

    /// A controller's state as the rig wants it. Menu itself is never a button here: its tap
    /// arrives as `startDown`.
    static func read(_ c: GCController, startDown: Bool = false, deadZone: Double = PadQuantize.stickDeadZone) -> PadReport? {
        if let g = c.extendedGamepad { return read(g, startDown: startDown, deadZone: deadZone) }
        if let m = c.microGamepad { return read(m) }
        return nil
    }

    static func read(_ g: GCExtendedGamepad, startDown: Bool = false, deadZone: Double = PadQuantize.stickDeadZone) -> PadReport {
        var buttons = 0
        func set(_ pressed: Bool, _ bit: Int) { if pressed { buttons |= bit } }
        set(g.dpad.up.isPressed, InputEncoder.up)
        set(g.dpad.down.isPressed, InputEncoder.down)
        set(g.dpad.left.isPressed, InputEncoder.left)
        set(g.dpad.right.isPressed, InputEncoder.right)
        set(g.buttonA.isPressed, InputEncoder.a)
        set(g.buttonB.isPressed, InputEncoder.b)
        set(g.buttonX.isPressed, InputEncoder.x)
        set(g.buttonY.isPressed, InputEncoder.y)
        set(g.leftShoulder.isPressed, InputEncoder.leftBumper)
        set(g.rightShoulder.isPressed, InputEncoder.rightBumper)
        set(g.leftThumbstickButton?.isPressed ?? false, InputEncoder.leftStick)
        set(g.rightThumbstickButton?.isPressed ?? false, InputEncoder.rightStick)
        set(startDown, InputEncoder.start)
        set(g.buttonOptions?.isPressed ?? false, InputEncoder.back)
        set(g.buttonHome?.isPressed ?? false, InputEncoder.guide)
        // A radial dead zone on both sticks, so a resting stick's drift doesn't reach the game.
        let left = PadQuantize.deadzone(x: PadQuantize.axis(g.leftThumbstick.xAxis.value),
                                        y: PadQuantize.axis(g.leftThumbstick.yAxis.value), inner: deadZone)
        let right = PadQuantize.deadzone(x: PadQuantize.axis(g.rightThumbstick.xAxis.value),
                                         y: PadQuantize.axis(g.rightThumbstick.yAxis.value), inner: deadZone)
        return PadReport(
            buttons: buttons,
            lt: PadQuantize.trigger(g.leftTrigger.value), rt: PadQuantize.trigger(g.rightTrigger.value),
            lx: left.x, ly: left.y, rx: right.x, ry: right.y
        )
    }

    /// The Siri Remote. A click near the edge of the clickpad is a direction, a click in the
    /// middle is A, and Play/Pause is B. A thumb only resting on the surface presses nothing.
    static func read(_ m: GCMicroGamepad) -> PadReport {
        var buttons = 0
        func set(_ pressed: Bool, _ bit: Int) { if pressed { buttons |= bit } }
        let x = m.dpad.xAxis.value
        let y = m.dpad.yAxis.value
        let clicked = m.buttonA.isPressed
        let edge = max(abs(x), abs(y)) > 0.5
        if clicked && edge {
            if abs(x) > abs(y) {
                set(x < 0, InputEncoder.left)
                set(x > 0, InputEncoder.right)
            } else {
                set(y > 0, InputEncoder.up)
                set(y < 0, InputEncoder.down)
            }
        }
        set(clicked && !edge, InputEncoder.a)
        set(m.buttonX.isPressed, InputEncoder.b)
        return PadReport(buttons: buttons)
    }

    // MARK: Names

    static func name(_ c: GCController) -> String {
        if let v = c.vendorName, !v.isEmpty { return v }
        return c.productCategory
    }

    /// For the log: what the controller says it is and which profiles tvOS gave it. Nothing
    /// that identifies the person.
    static func describe(_ c: GCController) -> String {
        let profile = c.extendedGamepad != nil ? "extended" : c.microGamepad != nil ? "micro" : "none"
        return "\(name(c)) [\(c.productCategory)] profile=\(profile) haptics=\(c.haptics != nil)"
    }
}
