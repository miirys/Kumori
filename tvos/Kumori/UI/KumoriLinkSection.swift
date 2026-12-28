import SwiftUI

/// Settings › Controllers › Kumori Link: pick the Android box that relays its controllers,
/// then see whether it's connected.
struct KumoriLinkSection: View {
    @ObservedObject private var link = KumoriLink.shared
    /// Forget and Connect replace the rows they sit in. Focus is handed to the row that takes
    /// their place, rather than left to fall out of the page.
    @FocusState private var focused: String?
    @State private var asking = false
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        Section("Kumori Link") {
            if let box = link.box {
                Button {} label: { SettingsRow(title: box.name, value: status, detail: advice) }
                    .focused($focused, equals: "box")
                    .accessibilityIdentifier("link-box")
                if link.status == .connected {
                    Button {} label: { SettingsRow(title: "Round Trip", value: link.roundTripMs.map { String(format: "%.1f ms", $0) } ?? "--") }
                        .accessibilityIdentifier("link-round-trip")
                }
                Button { asking = true } label: { SettingsRow(title: "Forget This Device\u{2026}") }
                    .accessibilityIdentifier("link-forget")
                    .alert("Forget \u{201C}\(box.name)\u{201D}?", isPresented: $asking) {
                        Button("Forget", role: .destructive) { change { link.forget() } }
                        Button("Cancel", role: .cancel) {}
                    } message: {
                        Text("Its controllers stop working with Kumori until you connect it again.")
                    }
            } else {
                if link.found.isEmpty {
                    Button {} label: {
                        SettingsRow(title: link.searching ? "Searching\u{2026}" : "None found",
                                    detail: "Open Kumori Link on an Android phone, tablet or TV box on this network")
                    }
                        .focused($focused, equals: "search")
                } else {
                    ForEach(link.found) { b in
                        Button { change { link.choose(b) } } label: { SettingsRow(title: b.name, value: "Connect") }
                            .focused($focused, equals: "found-\(b.name)")
                            .accessibilityIdentifier("link-found-\(b.name)")
                    }
                }
            }
        }
        .onAppear { if link.box == nil { link.search() } }
        .onDisappear { link.stopSearch() }
        .onChange(of: link.found) { _, now in follow(now) }
        .onChange(of: link.box) { _, box in if box == nil { link.search() } else { link.stopSearch() } }
    }

    /// The rows make room for one another, and focus goes along.
    private func change(_ what: () -> Void) {
        withAnimation(reduced ? TVMotion.reducedFade : TVMotion.panel) { what() }
        land()
    }

    /// Puts focus on the first row of the section once its new rows are there.
    private func land() {
        Task { @MainActor in
            for (i, wait) in [50, 150].enumerated() {
                try? await Task.sleep(for: .milliseconds(wait))
                // Asked again only if the first didn't take.
                if i > 0, focused != nil { return }
                if link.box != nil { focused = "box" }
                else { focused = link.found.first.map { "found-\($0.name)" } ?? "search" }
            }
        }
    }

    /// The row under focus can go away as boxes come and go. Focus moves to one that is there.
    private func follow(_ found: [KumoriLink.Box]) {
        guard link.box == nil, let row = focused, row == "search" || row.hasPrefix("found-") else { return }
        guard !found.contains(where: { row == "found-\($0.name)" }) else { return }
        land()
    }

    /// What to do next, when there is something to do.
    private var advice: String? {
        switch link.status {
        case .lost: return "Open Kumori Link on it, and check that both are on the same network"
        case .connected where link.controllers == 0: return "Connect a controller to it"
        case .connected: return link.boxModel.flatMap { $0 == link.box?.name ? nil : $0 }
        case .off, .connecting: return nil
        }
    }

    private var status: String {
        switch link.status {
        case .off: return "Off"
        case .connecting: return "Connecting\u{2026}"
        case .connected: return "Connected"
        case .lost: return "Not found"
        }
    }
}
