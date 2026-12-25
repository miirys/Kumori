import SwiftUI

/// What Menu does on each screen, for controllers relayed by Kumori Link: they can't send a
/// real Menu press, so `onBack` registers the same action here as well as with
/// `onExitCommand`.
@MainActor
final class LinkBack {
    static let shared = LinkBack()

    /// One screen: where it is and what Menu does there now.
    final class Entry {
        var frame = CGRect.zero
        var action: () -> Void = {}
        fileprivate var order = 0
    }

    private var entries: [Entry] = []
    private var counter = 0

    func add(_ e: Entry) {
        counter += 1
        e.order = counter
        if !entries.contains(where: { $0 === e }) { entries.append(e) }
    }

    func remove(_ e: Entry) { entries.removeAll { $0 === e } }

    /// The newest screen whose frame holds the focused item, or the newest of all when the
    /// focused item's frame isn't known. Newest, not smallest: a game's page opened from
    /// Settings lies over the pane, which stays registered underneath with a smaller frame.
    func action(around focused: CGRect?) -> (() -> Void)? {
        let live = entries.filter { $0.frame.width > 1 && $0.frame.height > 1 }
        let under = focused.map { f in live.filter { $0.frame.contains(CGPoint(x: f.midX, y: f.midY)) } } ?? live
        return under.max { $0.order < $1.order }?.action
    }
}

private struct OnBack: ViewModifier {
    let action: () -> Void
    @State private var entry = LinkBack.Entry()

    func body(content: Content) -> some View {
        // The action can hold values from the view that made it, so every update brings a new one.
        entry.action = action
        return content
            .onExitCommand(perform: action)
            .onGeometryChange(for: CGRect.self) { $0.frame(in: .global) } action: { frame in
                entry.frame = frame
            }
            // A tab that is shown again keeps its frame, so appearing is what registers it.
            .onAppear { LinkBack.shared.add(entry) }
            .onDisappear { LinkBack.shared.remove(entry) }
    }
}

extension View {
    /// Menu on the remote, and B on a controller relayed by Kumori Link.
    func onBack(perform action: @escaping () -> Void) -> some View {
        modifier(OnBack(action: action))
    }
}
