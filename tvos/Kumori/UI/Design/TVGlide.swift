import SwiftUI

// The one platter of a list. It lies behind the rows and goes along with focus, so there is
// always one of it and never two: leaving a row and reaching the next are one movement.

/// Where the row with focus is, and how it wants its platter.
struct TVPlatterMark {
    let bounds: Anchor<CGRect>
    let radius: CGFloat
    let pressed: Bool
}

private struct TVPlatterKey: PreferenceKey {
    static let defaultValue: TVPlatterMark? = nil
    static func reduce(value: inout TVPlatterMark?, nextValue: () -> TVPlatterMark?) { value = value ?? nextValue() }
}

private struct TVPlatterGlidesKey: EnvironmentKey {
    static let defaultValue = false
}

extension EnvironmentValues {
    /// Set by a list that draws the platter for its rows. Anywhere else a row brings its own.
    var tvPlatterGlides: Bool {
        get { self[TVPlatterGlidesKey.self] }
        set { self[TVPlatterGlidesKey.self] = newValue }
    }
}

extension View {
    /// Has the list's platter lie behind this row while `on`. Goes outside of whatever scales
    /// the row, whose size at rest is what counts.
    func tvPlatterRow(_ on: Bool, radius: CGFloat, pressed: Bool = false) -> some View {
        anchorPreference(key: TVPlatterKey.self, value: .bounds) { on ? TVPlatterMark(bounds: $0, radius: radius, pressed: pressed) : nil }
    }

    /// Draws one platter for all the rows in this view.
    func tvPlatterList(lift: CGFloat = 1.03) -> some View {
        environment(\.tvPlatterGlides, true)
            .backgroundPreferenceValue(TVPlatterKey.self) { mark in
                GeometryReader { geo in
                    GlidingPlatter(target: mark.map { geo[$0.bounds] }, radius: mark?.radius, pressed: mark?.pressed ?? false, lift: lift)
                }
            }
    }
}

private struct GlidingPlatter: View {
    let target: CGRect?
    let radius: CGFloat?
    let pressed: Bool
    let lift: CGFloat
    @Environment(\.tvReduceMotion) private var reduced
    @State private var place = CGRect.zero
    @State private var round: CGFloat = 18
    @State private var shown = false
    @State private var leftAt = Date.distantPast

    var body: some View {
        RoundedRectangle(cornerRadius: round, style: .continuous)
            .fill(TVColor.platter)
            .shadow(color: .black.opacity(shown && !reduced ? 0.5 : 0), radius: 26, y: 14)
            .frame(width: place.width, height: place.height)
            .scaleEffect(reduced || pressed || !shown ? 1 : lift)
            .animation(reduced ? nil : .spring(duration: 0.2, bounce: 0), value: pressed)
            .offset(x: place.minX, y: place.minY)
            .opacity(shown ? 1 : 0)
            .onChange(of: target, initial: true) { _, now in go(to: now) }
            .accessibilityHidden(true)
    }

    private func go(to now: CGRect?) {
        guard let now else {
            leftAt = Date()
            withAnimation(reduced ? TVMotion.reducedFade : .easeOut(duration: 0.18)) { shown = false }
            return
        }
        // Focus can be nowhere for a moment on its way from one row to the next.
        let glides = !reduced && place != .zero && (shown || Date().timeIntervalSince(leftAt) < 0.08)
        withAnimation(glides ? TVMotion.glide : nil) {
            place = now
            round = radius ?? round
        }
        if !shown { withAnimation(reduced ? TVMotion.reducedFade : TVMotion.lift) { shown = true } }
    }
}
