import SwiftUI

/// Asks before ending a running game (D05). One primitive for every route that can end a
/// session: Home's running row, the detail screen and the in-stream menu.
///
/// - Cancel has focus when it opens, so a reflexive Select does no harm.
/// - Back and Cancel call `cancel` and never `end`.
/// - `end` is called at most once per presentation, however fast Select is pressed.
///
/// Attach it with `.endSessionConfirmation(isPresented:title:onEnd:)` on the screen that asks.
/// It is presented as a full-screen modal, so focus can't wander out of the dialog.
struct EndSessionConfirmation: View {
    /// The game's name, so the question says which game ends.
    let title: String
    let cancel: () -> Void
    let end: () -> Void

    private enum Choice: Hashable { case cancel, end }

    @FocusState private var focus: Choice?
    @State private var done = false
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        ZStack {
            // Light enough that the game shows, blurred, through the glass.
            Color.black.opacity(0.42)
                .ignoresSafeArea()
                .accessibilityHidden(true)
            VStack(spacing: 0) {
                TVPowerGlyph(size: 96)
                    .padding(.bottom, 36)
                Text("End \(title)?")
                    .font(TVType.section)
                    .foregroundStyle(TVColor.primary)
                    .multilineTextAlignment(.center)
                    .lineLimit(3)
                    .accessibilityAddTraits(.isHeader)
                Text("Unsaved progress will be lost.")
                    .font(TVType.body)
                    .foregroundStyle(TVColor.secondary)
                    .multilineTextAlignment(.center)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, 12)
                HStack(spacing: 20) {
                    // The same system glass as the End Game button that opened this, equal
                    // widths and heights, so no flat grey pill sits on the glass.
                    Button(action: dismiss) {
                        Text("Cancel")
                            .frame(minWidth: 200, minHeight: GlassButton.label)
                    }
                    .modifier(GlassButton())
                    .fixedSize()
                    .focused($focus, equals: .cancel)
                    .accessibilityIdentifier("confirm-cancel")
                    // Not the system's destructive look, which floods the glass red. Apple's
                    // own pattern for a destructive choice on glass: glass with a faint warm
                    // tint and a soft red word at rest; focused, the same light platter as
                    // Cancel with the word in a deep system red (EndGlass below).
                    Button(action: confirm) {
                        EndGameLabel()
                            .frame(minWidth: 200, minHeight: GlassButton.label)
                    }
                    .modifier(EndGlass())
                    .fixedSize()
                    .accessibilityLabel("End Game")
                    .accessibilityHint("Unsaved progress will be lost.")
                    .focused($focus, equals: .end)
                    .accessibilityIdentifier("confirm-end")
                }
                .padding(.top, 44)
                .focusSection()
            }
            .padding(.horizontal, 64)
            .padding(.top, 52)
            .padding(.bottom, 56)
            .frame(width: TVTokens.dialogWidth)
            .tvLiquidGlass(radius: 48)
            .shadow(color: .black.opacity(0.5), radius: 60, y: 30)
            .tvAppear()
        }
        .defaultFocus($focus, .cancel)
        .task {
            // The screen underneath is disabled in the same update that shows the dialog, so
            // the focus engine may not take a request straight away. Ask until it lands, and
            // stop as soon as anything in the dialog has focus.
            for wait in [30, 150, 400, 800] {
                try? await Task.sleep(for: .milliseconds(wait))
                if focus != nil { return }
                focus = .cancel
            }
        }
        .onBack(perform: dismiss)
        // No identifier on this container: SwiftUI hands a container's identifier down to
        // every element inside, which would hide `confirm-cancel` and `confirm-end`.
    }

    private func dismiss() {
        guard !done else { return }
        done = true
        cancel()
    }

    private func confirm() {
        guard !done else { return }
        done = true
        end()
    }
}

extension View {
    /// Shows `EndSessionConfirmation` while `isPresented` is true. It is presented full screen
    /// over this view, so the focus engine moves into it the way it does for any modal, and
    /// nothing underneath can take focus. `onEnd` or `onCancel` runs once the dialog has gone,
    /// so focus is back on this screen when it does.
    func endSessionConfirmation(
        isPresented: Binding<Bool>,
        title: String,
        under: EndSessionUnderPicture.Stage? = nil,
        onStay: @escaping () -> Void = {},
        onCancel: @escaping () -> Void = {},
        onEnd: @escaping () -> Void
    ) -> some View {
        modifier(EndSessionPresenter(isPresented: isPresented, title: title, under: under, onStay: onStay, onCancel: onCancel, onEnd: onEnd))
    }
}

private struct EndSessionPresenter: ViewModifier {
    @Binding var isPresented: Bool
    let title: String
    /// Over a stream: the question goes under the picture, which steps back for it.
    let under: EndSessionUnderPicture.Stage?
    let onStay: () -> Void
    let onCancel: () -> Void
    let onEnd: () -> Void
    @State private var confirmed = false
    /// Keep Playing was pressed, which goes back to the game and not to what asked.
    @State private var stays = false
    /// End already ran for this presentation (the fallback beat the dismissal), so the
    /// dismissal that follows must report neither End nor Cancel.
    @State private var handled = false

    func body(content: Content) -> some View {
        content.fullScreenCover(isPresented: $isPresented, onDismiss: {
            // However it closed (Cancel, Back, or the system), only a press of End ends the game.
            if handled {
                handled = false
            } else if confirmed {
                confirmed = false
                onEnd()
            } else if stays {
                stays = false
                onStay()
            } else {
                onCancel()
            }
        }) {
            Group {
                if let under {
                    EndSessionUnderPicture(
                        title: title, stage: under,
                        stay: stay,
                        // Its words are gone by now. Left to the system, as the pane is, so that it
                        // gives the focus back to what asked.
                        cancel: { isPresented = false },
                        end: end
                    )
                } else {
                    EndSessionConfirmation(title: title, cancel: { isPresented = false }, end: end)
                }
            }
            .presentationBackground(.clear)
            // A dismissal that never reported must not swallow the next one's.
            .onAppear { handled = false }
        }
    }

    private func end() {
        confirmed = true
        isPresented = false
        // Don't rely on the cover's dismissal alone: presented over the stream it
        // didn't always report back, and the session was never ended. Whichever
        // comes first ends it, once.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) {
            guard confirmed else { return }
            confirmed = false
            // The cover may still report its dismissal after this; that report
            // is then ignored. If it already reported, it saw `confirmed` and ended.
            handled = true
            onEnd()
        }
    }

    private func stay() {
        stays = true
        withoutAnimation { isPresented = false }
        // As above.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) {
            guard stays else { return }
            stays = false
            handled = true
            onStay()
        }
    }
}

/// The End Game button's colours: Apple's dark-mode system red, softened for words on glass.
enum EndGlassInk {
    /// Words at rest: a soft coral red that reads on dark glass without shouting.
    static let rest = Color(red: 1, green: 0x6B / 255, blue: 0x63 / 255)
    /// The glass's tint: system red (#FF453A), let through the glass at rest.
    static let glow = Color(red: 1, green: 0x45 / 255, blue: 0x3A / 255)
    /// Words on the light focused platter: a deep system red that holds its contrast there.
    static let focused = Color(red: 0xD7 / 255, green: 0x1E / 255, blue: 0x1B / 255)
}

/// "End Game", coral on the tinted glass at rest, deep red on the focused platter.
private struct EndGameLabel: View {
    @Environment(\.isFocused) private var focused
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        Text("End Game")
            .foregroundStyle(focused ? EndGlassInk.focused : EndGlassInk.rest)
            .animation(reduced ? TVMotion.reducedFade : .easeOut(duration: 0.18), value: focused)
    }
}

/// The system's Liquid Glass button, the same size and shape as Cancel beside it, with a
/// warm red tint through the glass at rest. Before tvOS 26, the app's own glass.
private struct EndGlass: ViewModifier {
    func body(content: Content) -> some View {
        if #available(tvOS 26.0, *) {
            content
                .buttonStyle(.glass)
                .buttonBorderShape(.capsule)
                .controlSize(.large)
                .tint(EndGlassInk.glow.opacity(0.55))
        } else {
            content.buttonStyle(TVActionStyle(shape: .capsule, height: 86, alignment: .center))
        }
    }
}

/// Runs a change without the system's own animation for it.
func withoutAnimation(_ change: () -> Void) {
    var transaction = Transaction()
    transaction.disablesAnimations = true
    withTransaction(transaction, change)
}

/// "End this game?" over a running game. The game steps back onto its screen, as it does for the
/// menu's Overlay page, and the question comes up under it from the foot of the TV, with it. On the
/// way out both go back together. The same promises as `EndSessionConfirmation`: focus starts on the
/// way back, Back never ends anything, and only one answer counts.
struct EndSessionUnderPicture: View {
    /// What the screen around it does along with the question.
    struct Stage {
        /// Said before what will be lost.
        let told: String
        /// The question is on screen: the picture sets off.
        let arrive: () -> Void
        /// It goes, back to the menu or to the game.
        let leave: (_ toMenu: Bool) -> Void
    }

    /// Where the picture stands, on a stage of 1920 by 1080.
    static let picture = CGRect(x: 365, y: 105, width: 1190, height: 669.375)

    let title: String
    let stage: Stage
    let stay: () -> Void
    let cancel: () -> Void
    let end: () -> Void

    private enum Choice: Hashable { case stay, end }

    @FocusState private var focus: Choice?
    @State private var shown = false
    @State private var done = false
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        HStack(spacing: 60) {
            VStack(alignment: .leading, spacing: 8) {
                Text("End \(title)?")
                    .font(TVType.title)
                    .foregroundStyle(TVColor.primary)
                    .lineLimit(2)
                    .minimumScaleFactor(0.6)
                    .accessibilityAddTraits(.isHeader)
                Text(stage.told + "Unsaved progress will be lost.")
                    .font(TVType.body)
                    .foregroundStyle(TVColor.secondary)
                    .lineLimit(2)
                    .minimumScaleFactor(0.7)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            HStack(spacing: 36) {
                Button("Keep Playing") { leave(toMenu: false) }
                    .buttonStyle(FrostedStyle())
                    .focused($focus, equals: .stay)
                    .accessibilityIdentifier("confirm-cancel")
                Button("End Game") {
                    guard !done else { return }
                    done = true
                    end()
                }
                .buttonStyle(FrostedStyle(ending: true))
                .focused($focus, equals: .end)
                .accessibilityHint("Unsaved progress will be lost.")
                .accessibilityIdentifier("confirm-end")
            }
            .fixedSize()
            .focusSection()
        }
        .frame(width: Self.picture.width)
        .padding(.top, Self.picture.maxY + 56)
        // It hangs under the picture, whose lower edge comes up from the foot of the screen.
        .offset(y: shown || reduced ? 0 : 1080 - Self.picture.maxY)
        // Never fully clear, or the focus engine would skip it.
        .opacity(shown ? 1 : 0.02)
        .animation(motion, value: shown)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        .ignoresSafeArea()
        .defaultFocus($focus, .stay)
        .onAppear {
            shown = true
            stage.arrive()
        }
        .task {
            // As in EndSessionConfirmation: ask until focus is there.
            for wait in [30, 150, 400, 800] {
                try? await Task.sleep(for: .milliseconds(wait))
                if focus != nil || done { return }
                focus = .stay
            }
        }
        .onBack { leave(toMenu: true) }
    }

    /// The picture's own springs (StreamController.frame), as SwiftUI counts them.
    private var motion: Animation {
        reduced ? TVMotion.reducedFade : shown ? .spring(response: 0.47, dampingFraction: 0.84) : .spring(response: 0.34, dampingFraction: 1)
    }

    private func leave(toMenu: Bool) {
        guard !done else { return }
        done = true
        shown = false
        stage.leave(toMenu)
        DispatchQueue.main.asyncAfter(deadline: .now() + (reduced ? 0.12 : toMenu ? 0.22 : 0.32)) { toMenu ? cancel() : stay() }
    }

    /// Soft and matt: frost with hardly an edge to it. Under focus it lifts and turns light as
    /// buttons on Apple TV do, and End Game red.
    private struct FrostedStyle: ButtonStyle {
        var ending = false

        func makeBody(configuration: Configuration) -> some View { Face(configuration: configuration, ending: ending) }

        private struct Face: View {
            let configuration: ButtonStyleConfiguration
            let ending: Bool
            @Environment(\.isFocused) private var focused
            @Environment(\.tvReduceMotion) private var reduced

            var body: some View {
                configuration.label
                    .font(TVType.body.weight(.semibold))
                    .lineLimit(1)
                    .foregroundStyle(focused && !ending ? Color.black.opacity(0.88) : TVColor.primary)
                    .padding(.horizontal, 44)
                    .frame(minHeight: 86)
                    .background {
                        ZStack {
                            Capsule().fill(.ultraThinMaterial)
                            Capsule().fill(Color.white.opacity(0.1))
                            Capsule().fill(ending ? Color(red: 0xC8 / 255, green: 0x32 / 255, blue: 0x2B / 255) : Color.white.opacity(0.92))
                                .opacity(focused ? 1 : 0)
                            Capsule().strokeBorder(Color.white.opacity(0.08), lineWidth: 1)
                        }
                    }
                    .shadow(color: .black.opacity(focused ? 0.4 : 0), radius: 20, y: 12)
                    .scaleEffect(reduced ? 1 : configuration.isPressed ? 1 : focused ? 1.06 : 1)
                    .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.34, dampingFraction: 0.8), value: focused)
                    .animation(.easeOut(duration: 0.12), value: configuration.isPressed)
            }
        }
    }
}
