import SwiftUI

/// Typing into the game from the in-game menu: a sign-in, a chat line, a name. The Apple TV's
/// own keyboard takes the text, so the Siri Remote's microphone button dictates into it and a
/// controller can type on it. Send types it on the rig as key presses.
struct StreamKeyboard: View {
    let close: () -> Void
    @EnvironmentObject private var player: Player
    @Environment(\.tvReduceMotion) private var reduced
    @State private var text = ""
    @State private var sentNote: String?
    @FocusState private var focus: String?

    var body: some View {
        ZStack {
            Color.black.opacity(0.42)
                .ignoresSafeArea()
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 0) {
                Label("Type in the Game", systemImage: "keyboard")
                    .font(TVType.section)
                    .foregroundStyle(TVColor.primary)
                    .accessibilityAddTraits(.isHeader)
                // What was just sent takes this line's place, rather than a line of its own at
                // the bottom, which left the panel with an empty strip under the keys.
                Text(sentNote ?? "Hold the mic button to dictate")
                    .contentTransition(.opacity)
                    .animation(reduced ? TVMotion.reducedFade : .easeOut(duration: 0.25), value: sentNote)
                    .font(TVType.callout)
                    .foregroundStyle(TVColor.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, 10)

                TextField("Text to type", text: $text)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .focused($focus, equals: "field")
                    .padding(.top, 32)
                    .accessibilityIdentifier("keyboard-field")

                HStack(spacing: 18) {
                    Button { send(enter: false) } label: { Label("Send", systemImage: "paperplane.fill") }
                        .focused($focus, equals: "send")
                        .accessibilityIdentifier("keyboard-send")
                    Button { send(enter: true) } label: { Label("Send and Enter", systemImage: "return") }
                        .focused($focus, equals: "send-enter")
                        .accessibilityIdentifier("keyboard-send-enter")
                }
                .buttonStyle(TVActionStyle(shape: .capsule, alignment: .center))
                .fixedSize()
                // Sending empties the field. The pressed button stays enabled until focus is
                // back on the field, or focus would fall out of the panel.
                .disabled(text.isEmpty && focus?.hasPrefix("send") != true)
                .padding(.top, 28)
                .focusSection()

                Text("Case")
                    .font(TVType.caption.weight(.semibold))
                    .foregroundStyle(TVColor.tertiary)
                    .padding(.top, 32)
                HStack(spacing: 14) {
                    Button { setCase(.lowercased) } label: { Label("Lowercase", systemImage: "textformat.size.smaller") }
                        .focused($focus, equals: "lowercase")
                        .accessibilityIdentifier("keyboard-lowercase")
                    Button { setCase(.capitalizedFirst) } label: { Label("Capitalize First", systemImage: "textformat") }
                        .focused($focus, equals: "capitalize")
                        .accessibilityIdentifier("keyboard-capitalize")
                }
                .buttonStyle(TVActionStyle(shape: .capsule, height: 68, alignment: .center))
                .fixedSize()
                .disabled(text.isEmpty)
                .padding(.top, 14)
                .focusSection()

                Text("Keys")
                    .font(TVType.caption.weight(.semibold))
                    .foregroundStyle(TVColor.tertiary)
                    .padding(.top, 32)
                HStack(spacing: 14) {
                    key("Enter", "return", KeyText.enter)
                    key("Delete", "delete.left", KeyText.backspace)
                    key("Tab", "arrow.right.to.line", KeyText.tab)
                    key("Esc", "escape", KeyText.escape)
                }
                .buttonStyle(TVActionStyle(shape: .capsule, height: 68, alignment: .center))
                .fixedSize()
                .padding(.top, 14)
                .focusSection()
            }
            .padding(56)
            .frame(width: 1040, alignment: .leading)
            .tvLiquidGlass(radius: 48)
            .shadow(color: .black.opacity(0.45), radius: 50, y: 24)
        }
        .defaultFocus($focus, "field")
        .task {
            // The menu underneath gives focus up in the same moment, so the field may not get
            // it by itself, and with nothing focused Back would leave the app. Ask until
            // something here has it.
            for wait in [30, 150, 400] {
                try? await Task.sleep(for: .milliseconds(wait))
                if Task.isCancelled || focus != nil { return }
                focus = "field"
            }
        }
        .onBack(perform: close)
    }

    private func key(_ title: String, _ icon: String, _ k: KeyText.Key) -> some View {
        Button {
            player.press(k)
            sentNote = "Pressed \(title)"
        } label: {
            Label(title, systemImage: icon)
        }
        .focused($focus, equals: "key-\(title)")
        .accessibilityIdentifier("keyboard-key-\(title.lowercased())")
    }

    private enum CaseChange { case lowercased, capitalizedFirst }

    /// Rewrite the field's text before it's sent. Handy when the game's field is case-sensitive
    /// and the Apple TV keyboard or dictation capitalised something it shouldn't have.
    private func setCase(_ change: CaseChange) {
        guard !text.isEmpty else { return }
        switch change {
        case .lowercased:
            text = text.lowercased()
        case .capitalizedFirst:
            let lower = text.lowercased()
            text = lower.prefix(1).uppercased() + lower.dropFirst()
        }
        focus = "field"
    }

    private func send(enter: Bool) {
        guard !text.isEmpty else { return }
        let count = text.count
        // Emoji and letters a US keyboard has no key for (é, ß) can't be typed on the rig.
        let typed = KeyText.keys(text).count
        player.typeText(text, enter: enter)
        text = ""
        let entered = enter ? " and pressed Enter" : ""
        sentNote = typed == count
            ? "Typed \(count) \(count == 1 ? "character" : "characters")\(entered)"
            : "Typed \(typed) of \(count) characters\(entered), as a US keyboard has no key for the rest"
        focus = "field"
    }
}
