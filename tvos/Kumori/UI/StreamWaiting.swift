import SwiftUI

/// The game's own art behind the waiting and ended screens, held still and dimmed, so the
/// screen reads as "this game" without competing with the words on it.
struct StreamBackdrop: View {
    let game: Game?

    var body: some View {
        ZStack {
            TVColor.canvas
            if let game {
                TVArtwork(source: game.tvHero, title: "", titleOnPlaceholder: false, fill: true)
                    .opacity(0.55)
            }
            TVScrim(edge: .leading)
            LinearGradient(colors: [.clear, TVColor.canvas.opacity(0.9)], startPoint: .center, endPoint: .bottom)
        }
        .ignoresSafeArea()
        .accessibilityHidden(true)
    }
}

/// From Play to the first picture: the game, a plain bar for how far along it is, one line that
/// says what is happening now with a ring turning beside it, and Cancel.
struct StreamWaiting: View {
    let stage: String
    /// Place in the queue, when GeForce NOW says.
    let position: Int?
    @EnvironmentObject private var player: Player
    @Environment(\.tvReduceMotion) private var reduced
    @FocusState private var cancelFocused: Bool
    @State private var progress = WaitProgress()
    @State private var last = Date()
    private let clock = Timer.publish(every: 0.1, on: .main, in: .common).autoconnect()

    var body: some View {
        ZStack(alignment: .bottomLeading) {
            StreamBackdrop(game: player.game)
            VStack(alignment: .leading, spacing: 0) {
                Text(player.game?.title ?? "Starting your game")
                    .font(TVType.title)
                    .foregroundStyle(TVColor.primary)
                    .lineLimit(2)
                    .minimumScaleFactor(0.75)
                    .accessibilityAddTraits(.isHeader)
                StreamBar(share: progress.value)
                    .padding(.top, 34)
                HStack(spacing: 18) {
                    StreamRing(size: 30)
                        .frame(width: 30, height: 30)
                        .accessibilityHidden(true)
                    message
                    Spacer(minLength: 24)
                    if let more = position == nil ? progress.words : "Waiting for a free rig" {
                        Text(more)
                            .foregroundStyle(TVColor.secondary)
                            .contentTransition(reduced ? .opacity : .numericText(countsDown: true))
                            .lineLimit(1)
                    }
                }
                .font(TVType.body)
                .padding(.top, 26)
                Button { player.cancel() } label: { Text("Cancel") }
                    .buttonStyle(TVActionStyle(shape: .capsule, alignment: .center))
                    .fixedSize()
                    .focused($cancelFocused)
                    .accessibilityIdentifier("stream-cancel")
                    .padding(.top, 40)
            }
            .frame(maxWidth: 900, alignment: .leading)
            // The system's safe area already insets this screen; no second inset.
            .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.3), value: stage)
            .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.3), value: position)
            .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.3), value: progress.words)
        }
        .onReceive(clock) { now in
            var next = progress
            next.enter(player.waitStep)
            next.pass(now.timeIntervalSince(last))
            last = now
            // A jump in the queue glides; the small steps in between run on evenly.
            withAnimation(next.value - progress.value > 0.02 && !reduced ? .easeInOut(duration: 0.6) : .linear(duration: 0.1)) { progress = next }
        }
        .defaultFocus($cancelFocused, true)
        .task {
            // Cancel is the only thing here. If the focus engine hasn't put it there by
            // itself (the screen changed under it), Back would find nothing and leave the app.
            for wait in [30, 150, 400] {
                try? await Task.sleep(for: .milliseconds(wait))
                if Task.isCancelled || cancelFocused { return }
                cancelFocused = true
            }
        }
        .onBack { player.cancel() }
    }

    @ViewBuilder private var message: some View {
        if let position {
            Text(position == 1 ? "You\u{2019}re next in the queue" : "Number \(position.formatted()) in the queue")
                .foregroundStyle(TVColor.primary)
                .contentTransition(reduced ? .opacity : .numericText(countsDown: true))
                .accessibilityIdentifier("stream-queue-position")
        } else {
            Text(stage)
                .foregroundStyle(TVColor.primary)
                .contentTransition(.opacity)
                .fixedSize(horizontal: false, vertical: true)
                .accessibilityIdentifier("stream-stage")
        }
    }
}

/// The end of a session, or a stream that stopped. Says which, says why, and offers the
/// useful next step first.
struct StreamEnded: View {
    let message: String
    let error: Bool
    @EnvironmentObject private var player: Player
    @Environment(\.dynamicTypeSize) private var typeSize
    @FocusState private var focus: String?
    @State private var confirmEnd = false

    var body: some View {
        ZStack {
            StreamBackdrop(game: player.game)
            // One pane of glass in the middle of the game's art.
            VStack(spacing: 0) {
                Image(systemName: player.takenOver ? "desktopcomputer" : error ? "exclamationmark.triangle" : "checkmark")
                    .font(.system(size: 54, weight: .semibold))
                    .foregroundStyle(TVColor.primary)
                    .frame(height: 64)
                    .padding(.bottom, 24)
                    .accessibilityHidden(true)
                Text(player.takenOver ? "Playing on another device" : error ? "The stream stopped" : "Session ended")
                    .font(TVType.title)
                    .foregroundStyle(TVColor.primary)
                    .accessibilityAddTraits(.isHeader)
                if let title = player.game?.title {
                    Text(title)
                        .font(TVType.callout.weight(.semibold))
                        .foregroundStyle(TVColor.secondary)
                        .lineLimit(1)
                        .padding(.top, 8)
                }
                Text(message)
                    .font(TVType.body)
                    .foregroundStyle(TVColor.primary)
                    .multilineTextAlignment(.center)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, 24)
                    .accessibilityIdentifier("stream-ended-message")
                if error, !player.takenOver, let t = player.trace {
                    // Enough to tell one failure from another in a photo of the screen.
                    Text("Last step: \(t.lastGood?.label ?? "Play pressed"), \(String(format: "%.0f", t.elapsed)) s\nLaunch \(t.id), Kumori \(BuildInfo.current.display)")
                        .font(TVType.detail.monospacedDigit())
                        .foregroundStyle(TVColor.tertiary)
                        .multilineTextAlignment(.center)
                        .padding(.top, 18)
                        .accessibilityIdentifier("stream-launch-trace")
                }
                actions
                    .padding(.top, 40)
                    .focusSection()
            }
            .padding(.horizontal, 64)
            .padding(.top, 48)
            .padding(.bottom, 48)
            .frame(width: 1000)
            .tvLiquidGlass(radius: 48)
            .tvAppear()
        }
        .defaultFocus($focus, first)
        .task {
            // Arrives as the stream goes, while the controller is handed back to the interface,
            // so the focus engine may not land on it by itself. Every button here is tagged, so
            // nil means nothing here has focus.
            for wait in [30, 150, 400] {
                try? await Task.sleep(for: .milliseconds(wait))
                if Task.isCancelled || focus != nil { return }
                focus = first
            }
        }
        .onBack { player.dismiss() }
        .endSessionConfirmation(
            isPresented: $confirmEnd, title: player.game?.title ?? "this game",
            onCancel: { focus = "end" },
            onEnd: { player.quit() }
        )
    }

    private var first: String { error && !player.takenOver ? "retry" : "close" }
    private var offersSafe: Bool { error && !player.takenOver && player.offerSafeRetry }
    /// The game is still on, but it is the other device's to end when that has it.
    private var offersEnd: Bool { error && !player.takenOver && player.holdsSession }

    /// The buttons side by side, or one under the other when all four are there or the text
    /// is large: in one row they ran out past both sides of the glass. One layout that changes
    /// shape, so a button never loses focus to a second copy of itself.
    private var actions: some View {
        let stacked = typeSize.isAccessibilitySize || (offersSafe && offersEnd)
        let layout = stacked ? AnyLayout(VStackLayout(spacing: 8)) : AnyLayout(HStackLayout(spacing: 16))
        return layout {
            if error {
                Button { player.retry() } label: { Text(player.takenOver ? "Play Here" : "Try Again") }
                    .focused($focus, equals: "retry")
                    .accessibilityIdentifier("stream-retry")
            }
            if offersSafe {
                Button { player.retrySafe() } label: { Text("Try 1080p at 60 fps") }
                    .focused($focus, equals: "safe")
                    .accessibilityIdentifier("stream-retry-safe")
            }
            if offersEnd {
                // The game may still be running in the cloud. It can be ended here,
                // rather than left to block the next launch.
                Button { confirmEnd = true } label: { Text("End Game") }
                    .buttonStyle(StreamRowStyle(alignment: .center, chosen: true, ending: true))
                    .focused($focus, equals: "end")
                    .accessibilityIdentifier("stream-end-session")
            }
            Button { player.dismiss() } label: { Text(error ? "Close" : "Done") }
                .focused($focus, equals: "close")
                .accessibilityIdentifier("stream-close")
        }
        .buttonStyle(StreamRowStyle(alignment: .center, chosen: true))
        .frame(width: stacked ? 520 : error ? (offersSafe || offersEnd ? 860 : 560) : 280)
        .fixedSize(horizontal: false, vertical: true)
    }
}
