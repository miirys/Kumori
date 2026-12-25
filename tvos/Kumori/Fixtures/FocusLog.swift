import SwiftUI

/// Temporary, for finding out where focus goes after an early Back.
@MainActor func focusNote(_ s: @autoclosure () -> String) {
#if DEBUG
    FocusLog.shared.note(s())
#endif
}

#if DEBUG
/// What the focus engine has focused, sampled as it changes, with the app's own events
/// between. Runs with `-focusLog 1`.
@MainActor final class FocusLog {
    static let shared = FocusLog()
    static let on = UserDefaults.standard.string(forKey: "focusLog") == "1"
    /// Which way of taking focus back to try: none, state, engine.
    static let way = UserDefaults.standard.string(forKey: "focusReturn") ?? "engine"
    /// How a page asks for focus as it opens: tries (the old three), held, engine.
    static let page = UserDefaults.standard.string(forKey: "pageFocus") ?? "held"

    private(set) var lines: [String] = []
    private let start = CACurrentMediaTime()
    private var last = ""

    func note(_ s: String) {
        guard Self.on else { return }
        lines.append("\(Int((CACurrentMediaTime() - start) * 1000)) \(s)")
    }

    func run() async {
        while !Task.isCancelled {
            let now = LinkNavigator.focusedDescription
            if now != last {
                last = now
                note("ENGINE \(now)")
            }
            try? await Task.sleep(for: .milliseconds(8))
        }
    }
}

/// The log as an accessibility element, brought up to date once a second.
struct FocusLogView: View {
    @State private var text = ""

    var body: some View {
        Text(text)
            .font(.system(size: 4))
            .foregroundStyle(Color.clear)
            .allowsHitTesting(false)
            .accessibilityIdentifier("focus-log")
            .task { await FocusLog.shared.run() }
            .task {
                while !Task.isCancelled {
                    text = FocusLog.shared.lines.suffix(400).joined(separator: "\n")
                    try? await Task.sleep(for: .seconds(1))
                }
            }
    }
}
#endif
