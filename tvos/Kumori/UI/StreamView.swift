import AVKit
import Combine
import CoreMedia
import GameController
import LiveKitWebRTC
import SwiftUI
import UIKit

/// Puts the stream on screen above everything else, and takes it down again.
@MainActor
enum StreamPresenter {
    private static weak var shown: StreamController?

    /// The stream screen is up, or on its way up.
    static var isShowing: Bool { shown != nil }

    /// `c` is the stream screen, and hasn't been sent away.
    static func isCurrent(_ c: StreamController) -> Bool { shown === c }

    static func show(player: Player, settings: Settings, app: AppModel, tries: Int = 0) {
        guard shown == nil, player.active else { return }
        let scenes = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }
        let scene = scenes.first { $0.activationState == .foregroundActive } ?? scenes.first
        let window = scene?.windows.first(where: \.isKeyWindow) ?? scene?.windows.first
        guard var top = window?.rootViewController else {
            retry(player: player, settings: settings, app: app, tries: tries)
            return
        }
        while let next = top.presentedViewController, !next.isBeingDismissed { top = next }
        // The last stream (or a detail page) may still be animating away. Presenting on top
        // of it fails without a word, which used to leave a launch running with no screen.
        if top.isBeingDismissed || top.presentedViewController != nil {
            retry(player: player, settings: settings, app: app, tries: tries)
            return
        }
        let c = StreamController(player: player, settings: settings, app: app)
        c.modalPresentationStyle = .fullScreen
        c.modalTransitionStyle = .crossDissolve
        shown = c
        top.present(c, animated: true) {
            player.presented(true)
            // Backed out while the screen was still coming up: the dismissal asked for then
            // was dropped, which left a black screen with nothing on it.
            if !player.active { hide() }
        }
    }

    private static func retry(player: Player, settings: Settings, app: AppModel, tries: Int) {
        guard tries < 8 else {
            player.presented(false)
            return
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) {
            show(player: player, settings: settings, app: app, tries: tries + 1)
        }
    }

    static func hide() {
        guard let c = shown else { return }
        // UIKit drops a dismissal asked for mid-presentation without a word. The completion
        // above takes the screen down once it has arrived.
        if c.isBeingPresented { return }
        shown = nil
        // Already off screen under the keyboard, it won't be told again that it left.
        if c.viewIfLoaded?.window == nil { c.letGo() }
        // Ask the screen underneath. Asked of the stream itself while it had the keyboard or
        // the End Game question up, UIKit took down only that, and left the stream on screen
        // with nothing in it.
        if let below = c.presentingViewController, below.presentedViewController === c {
            below.dismiss(animated: true)
        } else {
            c.dismiss(animated: true)
        }
    }
}

/// Hosts the video and what is drawn over it. While a game is being played, controller
/// presses go to the game only, so B doesn't back out of the stream.
final class StreamController: GCEventViewController {
    private let player: Player
    private let settings: Settings
    private let videoView = PictureView(frame: .zero)
    /// The dark frame around the picture while it stands beside the menu.
    private let bezel = UIView()
    private let overlay: UIHostingController<AnyView>
    private var track: LKRTCVideoTrack?
    private var watching = Set<AnyCancellable>()
    /// Kept from when the window was there, so the TV's mode can be put back after the
    /// window is gone.
    private weak var heldDisplayManager: AVDisplayManager?
    /// The rate the display criteria were last set for.
    private var matchedFps: Int?

    init(player: Player, settings: Settings, app: AppModel) {
        self.player = player
        self.settings = settings
        overlay = UIHostingController(rootView: AnyView(
            StreamOverlay().environmentObject(player).environmentObject(settings).environmentObject(app)
        ))
        super.init(nibName: nil, bundle: nil)
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) { fatalError("not used") }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black
        bezel.backgroundColor = UIColor(white: 0.13, alpha: 1)
        bezel.layer.cornerCurve = .continuous
        bezel.alpha = 0
        bezel.isUserInteractionEnabled = false
        view.addSubview(bezel)
        for v in [videoView, overlay.view!] {
            v.frame = view.bounds
            v.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        }
        view.addSubview(videoView)
        addChild(overlay)
        overlay.view.backgroundColor = .clear
        view.addSubview(overlay.view)
        overlay.didMove(toParent: self)

        // The native receiver draws into the same view, without a WebRTC track.
        videoView.feed.filters = player.filters.pass
        player.screen = videoView.feed
        player.$video.receive(on: RunLoop.main).sink { [weak self] t in self?.show(t) }.store(in: &watching)
        player.$phase.combineLatest(player.$menuOpen).receive(on: RunLoop.main).sink { [weak self] phase, menu in
            // The remote and controller drive Kumori's own screens until the picture is up,
            // and again whenever the menu is open.
            guard let self else { return }
            let own = InputOwner.forStream(live: phase == .live, menuOpen: menu) == .interface
            if self.controllerUserInteractionEnabled != own {
                self.controllerUserInteractionEnabled = own
                // Hand focus to whatever is on screen now. Without this the menu can come up
                // with nothing focused, and Back would then leave the app.
                self.setNeedsFocusUpdate()
                self.updateFocusIfNeeded()
            }
            // Only a stream keeps the screen awake. The "stream stopped" screen may sit
            // there unattended, so it lets the screen saver start.
            var over = false
            if case .some(.ended) = phase { over = true }
            Awake.shared.stream(phase != nil && !over)
            self.matchDisplay(phase != nil && !over)
        }.store(in: &watching)
        player.$framed.combineLatest(player.$asksEnd).map { framed, asks in asks ? Pose.centre : framed ? .beside : .whole }
            .removeDuplicates().dropFirst().receive(on: RunLoop.main).sink { [weak self] pose in
                // Ended from its frame, it dissolves with the screen from where it stands.
                guard let self, !(pose == .whole && self.isBeingDismissed) else { return }
                self.frame(pose)
            }.store(in: &watching)
    }

    /// How the picture stands: all over the screen, beside the menu's Overlay page, or in the
    /// middle over "End this game?".
    private enum Pose { case whole, beside, centre }
    private var pose = Pose.whole

    /// Where the picture stands in its frame. Beside the menu that is the middle of what the menu
    /// leaves free.
    private func stand(_ pose: Pose) -> CGRect {
        if pose == .centre {
            let k = view.bounds.width / 1920, p = EndSessionUnderPicture.picture
            return CGRect(x: p.minX * k, y: p.minY * k, width: p.width * k, height: p.height * k)
        }
        // The menu is wider with large text.
        let left: CGFloat = traitCollection.preferredContentSizeCategory.isAccessibilityCategory ? 1060 : 860
        let free = CGRect(x: left, y: 0, width: 1840 - left, height: 1080)
        let k = view.bounds.width / 1920, height = free.width * 9 / 16
        return CGRect(x: free.minX * k, y: (free.midY - height / 2) * k, width: free.width * k, height: height * k)
    }

    /// Springs the running picture back into its frame, or out to the whole screen again, the same
    /// way for both places. Only its transform moves. The frames go on arriving as they did.
    private func frame(_ next: Pose) {
        pose = next
        let on = next != .whole
        let to = stand(next), scale = to.width / max(1, view.bounds.width)
        let small = CGAffineTransform(translationX: to.midX - view.bounds.midX, y: to.midY - view.bounds.midY).scaledBy(x: scale, y: scale)
        let edge: CGFloat = 14, round: CGFloat = 22
        bezel.bounds = CGRect(x: 0, y: 0, width: view.bounds.width + 2 * edge / scale, height: view.bounds.height + 2 * edge / scale)
        bezel.center = CGPoint(x: view.bounds.midX, y: view.bounds.midY)
        bezel.layer.cornerRadius = (round + edge) / scale
        videoView.layer.cornerCurve = .continuous
        // Cut only while it is small: the whole picture goes to the screen untouched.
        if on { videoView.layer.masksToBounds = true }
        let place = { [self] in
            for v in [videoView, bezel] { v.transform = on ? small : .identity }
            videoView.layer.cornerRadius = on ? round / scale : 0
        }
        let done: (Bool) -> Void = { [weak self] _ in
            guard let self, self.pose == .whole else { return }
            self.videoView.layer.masksToBounds = false
        }
        if UIAccessibility.isReduceMotionEnabled {
            UIView.animate(withDuration: 0.12, animations: { self.videoView.alpha = 0; self.bezel.alpha = 0 }) { _ in
                place()
                UIView.animate(withDuration: 0.12, animations: { self.videoView.alpha = 1; self.bezel.alpha = on ? 1 : 0 }, completion: done)
            }
            return
        }
        // It starts from wherever it is, so turning back half way never jumps.
        UIView.animate(withDuration: on ? 0.62 : 0.5, delay: 0, usingSpringWithDamping: on ? 0.84 : 1, initialSpringVelocity: 0,
                       options: [.beginFromCurrentState, .allowUserInteraction], animations: {
            place()
            self.bezel.alpha = on ? 1 : 0
        }, completion: done)
    }

    override var preferredFocusEnvironments: [UIFocusEnvironment] { [overlay] }

    /// The window's display manager, where this tvOS still has one. Version 1.2.1 asked for
    /// it without checking, and on the reported Apple TV that selector was missing, which ended
    /// the app the moment Play was pressed. Every use goes through `StreamDisplay.manager`.
    private var displayManager: AVDisplayManager? {
        if let m = StreamDisplay.manager(of: view.window) { heldDisplayManager = m }
        return heldDisplayManager
    }

    /// Asks the TV for SDR at the stream's frame rate while a stream is up. An Apple TV left
    /// at 50 Hz would judder, and one left in HDR would tone-map the picture. The system only
    /// switches if "Match Content" is on in its settings.
    private func matchDisplay(_ on: Bool) {
        guard let manager = displayManager else { return }
        // While Kumori holds the TV at 120 Hz itself, the system's matching would only fight it.
        guard on, !HDMIMode.holding else {
            manager.preferredDisplayCriteria = nil
            matchedFps = nil
            return
        }
        // The rate of the stream really playing, once it is known: a resumed session keeps its
        // own mode, which can differ from the one in Settings.
        let wanted = player.safeAttempt ? 60 : (player.playing?.fps ?? settings.mode.fps)
        // A fast stream on a box that offers 120 Hz is HDMIMode's to switch. Asked for 60 Hz
        // SDR here as well, the system's switch (out of HDR, say) landed on top of HDMIMode's
        // and the TV stayed at 60 Hz.
        if wanted > 60, (HDMIMode.fastestRate ?? 0) >= wanted {
            if manager.preferredDisplayCriteria != nil { manager.preferredDisplayCriteria = nil }
            matchedFps = nil
            return
        }
        // Never ask the system for more than tvOS itself reports; HDMIMode handles 120 Hz.
        let fps = min(wanted, max(60, UIScreen.main.maximumFramesPerSecond))
        guard manager.isDisplayCriteriaMatchingEnabled, manager.preferredDisplayCriteria == nil || matchedFps != fps else { return }
        if let criteria = StreamDisplay.criteria(fps: fps) {
            manager.preferredDisplayCriteria = criteria
            matchedFps = fps
        }
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        // The window only exists from here on.
        var over = false
        if case .some(.ended) = player.phase { over = true }
        matchDisplay(player.phase != nil && !over)
        // Back from under the keyboard: the controller goes to whoever had it.
        let own = InputOwner.forStream(live: player.phase == .live, menuOpen: player.menuOpen) == .interface
        if controllerUserInteractionEnabled != own { controllerUserInteractionEnabled = own }
    }

    /// Something full screen, like tvOS's keyboard, is over the stream, which goes on under it.
    private var covered: Bool { StreamPresenter.isCurrent(self) && presentedViewController != nil }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        // Hand the controllers back to the interface before this screen goes. Left off, a
        // stream that ended while live kept this controller swallowing button presses after
        // it was gone, so A did nothing on the game pages until the app was restarted.
        controllerUserInteractionEnabled = true
    }

    override func viewDidDisappear(_ animated: Bool) {
        super.viewDidDisappear(animated)
        controllerUserInteractionEnabled = true
        // Only covered: the picture, the TV's mode and the screen saver stay as they are. Taking
        // them down here left the game black, or at another refresh rate, once it was back.
        guard !covered else { return }
        letGo()
        HDMIMode.streamScreenClosed()
    }

    /// Hands back the picture, the display criteria and the screen saver. Safe to do twice.
    /// The 120 Hz mode goes back by itself: changed during a dismissal, it stalled the screen.
    func letGo() {
        show(nil)
        if player.screen === videoView.feed { player.screen = nil }
        heldDisplayManager?.preferredDisplayCriteria = nil
        matchedFps = nil
        Awake.shared.stream(false)
    }

    private func show(_ t: LKRTCVideoTrack?) {
        guard t !== track else { return }
        track?.remove(videoView.feed)
        track = t
        videoView.feed.reset()
        guard let t else { return }
        let p = player
        // The first frame handed to the screen is the first moment there is a picture to see.
        videoView.feed.onFirst = { p.frameShown() }
        t.add(videoView.feed)
    }
}

/// The TV's display mode while streaming, in one place so the lookup is always guarded.
@MainActor
enum StreamDisplay {
    /// The window's `avDisplayManager`, or nil where this tvOS doesn't answer to it.
    static func manager(of window: UIWindow?) -> AVDisplayManager? {
        let key = "avDisplayManager"
        guard let window, window.responds(to: NSSelectorFromString(key)) else { return nil }
        return window.value(forKey: key) as? AVDisplayManager
    }

    /// SDR, 1080p H.264 at the given rate: what a GeForce NOW stream looks like to the TV.
    static func criteria(fps: Int) -> AVDisplayCriteria? {
        var format: CMFormatDescription?
        CMVideoFormatDescriptionCreate(
            allocator: kCFAllocatorDefault, codecType: kCMVideoCodecType_H264,
            width: 1920, height: 1080, extensions: nil, formatDescriptionOut: &format
        )
        guard let format else { return nil }
        return AVDisplayCriteria(refreshRate: Float(fps), formatDescription: format)
    }
}

/// Everything drawn over the video (U10–U12): the way to a picture, the end of a session,
/// the stats line, a passing notice and the in-game menu.
struct StreamOverlay: View {
    @EnvironmentObject private var player: Player
    @EnvironmentObject private var settings: Settings
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        ZStack {
            if let waiting {
                StreamWaiting(stage: waiting.stage, position: waiting.position).transition(.opacity)
            }
            if case .ended(let message, let error) = player.phase {
                StreamEnded(message: message, error: error).transition(.opacity)
            }
            if player.phase == .live {
                if settings.showStats, !player.menuOpen || player.showsStats {
                    StreamStatsPanel().transition(StreamStatsPanel.arrival(low: settings.statsCorner.low, large: settings.statsDetailed, reduced: reduced))
                }
                // Held at the bottom by a stack around them, so each is only as tall as itself
                // and slides in by its own height. Framed to the screen, they came in from a
                // whole screen away.
                ZStack(alignment: .bottom) {
                    if let left = player.idleLeft, !player.menuOpen {
                        StreamIdleWarning(secondsLeft: left)
                            .transition(reduced ? .opacity : .move(edge: .bottom).combined(with: .opacity))
                    } else if let notice = player.notice, !player.menuOpen {
                        StreamNotice(text: notice)
                            .transition(reduced ? .opacity : .move(edge: .bottom).combined(with: .opacity).combined(with: .scale(scale: 0.94, anchor: .bottom)))
                    }
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
                if player.menuOpen {
                    StreamMenu().transition(.asymmetric(
                        insertion: .identity,
                        removal: .modifier(active: MenuExit(on: true), identity: MenuExit(on: false))
                    ))
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .animation(TVMotion.panel(reduced: reduced), value: player.menuOpen)
        .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.25), value: player.phase)
        .animation(TVMotion.panel(reduced: reduced), value: player.notice)
        .animation(TVMotion.panel(reduced: reduced), value: settings.showStats)
        .animation(TVMotion.panel(reduced: reduced), value: player.idleLeft == nil)
        .animation(TVMotion.panel(reduced: reduced), value: player.belowTarget)
    }

    /// One waiting screen from Play to the picture. As separate screens for starting, queued
    /// and connecting, every step faded the whole screen out and in again, dimming the art,
    /// and took focus off Cancel.
    private var waiting: (stage: String, position: Int?)? {
        switch player.phase {
        case .starting(let text), .connecting(let text): return (text, nil)
        case .queued(let position): return ("Waiting for a free rig", position)
        default: return nil
        }
    }
}

/// Two minutes before the idle timer ends a session: what will happen, when, and how to
/// stop it. Any button on any controller does.
private struct StreamIdleWarning: View {
    let secondsLeft: Double
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        HStack(spacing: 28) {
            Image(systemName: "hourglass")
                .font(.system(size: 44, weight: .semibold))
                .foregroundStyle(TVColor.primary)
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 6) {
                Text("Still playing?")
                    .font(TVType.callout.weight(.semibold))
                    .foregroundStyle(TVColor.primary)
                Text("Press any button to keep playing")
                    .font(TVType.caption)
                    .foregroundStyle(TVColor.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Text(Self.clock(secondsLeft))
                .font(.system(size: 54, weight: .bold).monospacedDigit())
                .foregroundStyle(TVColor.primary)
                .contentTransition(.numericText(countsDown: true))
                .animation(reduced ? nil : .snappy, value: Int(secondsLeft))
        }
        .padding(.horizontal, 40)
        .padding(.vertical, 28)
        // As wide as its words: given a width, the glass ran on empty past both ends.
        .tvLiquidGlass(radius: 36)
        .shadow(color: .black.opacity(0.4), radius: 40, y: 20)
        .padding(.bottom, TVTokens.group)
        .frame(maxWidth: .infinity)
        .allowsHitTesting(false)
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier("stream-idle-warning")
    }

    /// "1:52".
    static func clock(_ s: Double) -> String {
        let t = max(0, Int(s.rounded(.up)))
        return String(format: "%d:%02d", t / 60, t % 60)
    }
}

/// A passing message at the bottom of the picture. It goes by itself after eight seconds.
private struct StreamNotice: View {
    let text: String
    @EnvironmentObject private var player: Player

    var body: some View {
        Text(text)
            .font(TVType.callout)
            .foregroundStyle(TVColor.primary)
            .multilineTextAlignment(.center)
            .padding(.horizontal, TVTokens.group)
            .padding(.vertical, TVTokens.medium)
            // The same glass as everything else over the game, as wide as its words. The
            // limit goes outside the glass, so a short notice isn't a long empty bar.
            .tvLiquidGlass(radius: 28)
            .frame(maxWidth: 1100)
            // Bottom centre: the stats line owns the top trailing corner.
            .padding(.bottom, TVTokens.group)
            .frame(maxWidth: .infinity)
            .allowsHitTesting(false)
            .accessibilityIdentifier("stream-notice")
            .task(id: text) {
                try? await Task.sleep(for: .seconds(8))
                if !Task.isCancelled, player.notice == text { player.notice = nil }
            }
    }
}
