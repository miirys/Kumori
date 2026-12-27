import SwiftUI

// Settings (U07–U09), laid out for the whole screen the way the best TV apps do it: the
// categories down the left with the account at their foot, and the chosen category's page to
// the right, in the same order and words as Kumori for PC.
// Moving along the categories shows each page at once; Select or Right goes into it, Back
// comes out. A choice opens its own page inside the pane, sliding in from the right.

/// Every page Settings can show. Fixtures open a page directly by passing a path.
enum SettingsRoute: Hashable {
    case stream, sound, playing, dlss, controllers, appearance, playtime, about, account
    case debug, picture
    case mode, fps, codec, bitrate, region
    case dlssModel, dlssQuality, dlssRays, dlssFrames
    case launchLog
    case idle
    case audio
    case displayChain, sendLog, api
}

/// What Settings moves focus to by itself: a category on the left, or a row that opens a page.
enum SettingsFocus: Hashable {
    case rail(SettingsRoute)
    case row(SettingsRoute)
    /// A row by position, on a page whose rows open nothing (Playtime, About). It names its
    /// page: the one sliding out is still on screen while the next comes in.
    case item(SettingsRoute, Int)
    /// A choice on a choice page, by position.
    case choice(Int)
}

struct SettingsView: View {
    /// The category whose page is on the pane.
    @State private var category: SettingsRoute
    /// Pages opened inside the category, deepest last.
    @State private var path: [SettingsRoute]
    @State private var motion = PaneMotion.category(down: true)
    /// While a page slides in or out, focus briefly lands wherever the engine puts it; that
    /// mustn't count as choosing a category.
    @State private var settling = false
    @State private var landing: Task<Void, Never>?
    @State private var startInPane: Bool
    @FocusState private var focus: SettingsFocus?
    /// The soft fill behind the category on show glides from one category to the next.
    @Namespace private var railGlide
    @Environment(\.tvReduceMotion) private var reduced
    @EnvironmentObject private var app: AppModel

    @State private var signingOut = false

    init(path: [SettingsRoute] = []) {
        _category = State(initialValue: path.first ?? .stream)
        _path = State(initialValue: Array(path.dropFirst()))
        _startInPane = State(initialValue: !path.isEmpty)
    }

    var body: some View {
        HStack(alignment: .top, spacing: SettingsMetrics.paneGap) {
            GeometryReader { geo in
                // It only scrolls at the largest text sizes, where it no longer fits.
                ScrollView(.vertical) {
                    VStack(alignment: .leading, spacing: 0) {
                        rail
                        Spacer(minLength: TVTokens.group)
                        foot
                    }
                    .frame(minHeight: geo.size.height, alignment: .top)
                }
                .scrollIndicators(.hidden)
                .scrollClipDisabled()
            }
            .frame(width: SettingsMetrics.railWidth)
            .focusSection()
            // Left from the pane lands on the category on show.
            .defaultFocus($focus, .rail(category), priority: .userInitiated)

            paneContent
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                // A page scrolls away under the tab bar, and past the foot of the screen.
                .mask {
                    LinearGradient(stops: [.init(color: .clear, location: 0), .init(color: .black, location: 0.035),
                                           .init(color: .black, location: 0.93), .init(color: .clear, location: 1)],
                                   startPoint: .top, endPoint: .bottom)
                        .padding(.horizontal, -TVTokens.safeX)
                }
                .focusSection()
                .onBack(perform: back)
        }
        .padding(.top, SettingsMetrics.top)
        // Down from the tab bar lands on the category on show, never somewhere in the pane.
        .defaultFocus($focus, .rail(category), priority: .userInitiated)
        .environment(\.settingsNav, SettingsNav(open: open, page: { [category] + path }, focus: $focus))
        .alert("Sign out of GeForce NOW?", isPresented: $signingOut) {
            Button("Cancel", role: .cancel) {}
            Button("Sign Out", role: .destructive) { app.signOut() }
        } message: {
            Text("Games still running in the cloud keep running.")
        }
        .onChange(of: focus) { _, now in
            guard case .rail(let route)? = now, route != category, !settling else { return }
            show(category: route)
        }
        .task {
            // Fixtures that open a page start with focus on it.
            guard startInPane else { return }
            startInPane = false
            for wait in [300, 300, 400] {
                try? await Task.sleep(for: .milliseconds(wait))
                if case .rail? = focus {} else if focus != nil { return }
                // A choice page puts focus on its own choice.
                if path.isEmpty { enterPane() } else if let first = Self.firstRow[current] { focus = .row(first) }
            }
        }
    }

    /// The categories, in three groups set apart by space: the stream, what plays it, and the app.
    private var rail: some View {
        VStack(alignment: .leading, spacing: SettingsMetrics.railGap) {
            link(.stream, "Stream", "play.tv")
            link(.sound, "Sound", "speaker.wave.2")
            link(.playing, "While Playing", "chart.bar")
            link(.dlss, "DLSS", "square.stack.3d.up")
            link(.controllers, "Controllers", "gamecontroller").padding(.top, SettingsMetrics.railBreak)
            link(.appearance, "Appearance", "paintpalette").padding(.top, SettingsMetrics.railBreak)
            link(.playtime, "Playtime", "stopwatch")
            link(.about, "About", "info.circle")
        }
    }

    /// The hours left, whose they are, and the way out.
    private var foot: some View {
        VStack(alignment: .leading, spacing: SettingsMetrics.railGap) {
            HoursLeft()
                .padding(.horizontal, SettingsMetrics.railItemInset)
                .padding(.bottom, TVTokens.medium)
            Button { enterPane() } label: { AccountRailItem() }
                .buttonStyle(SettingsRailStyle(selected: category == .account, glide: railGlide))
                .accessibilityAddTraits(category == .account ? .isSelected : [])
                .focused($focus, equals: .rail(.account))
                .accessibilityIdentifier("settings-account")
            Button { signingOut = true } label: {
                SettingsRailItem(title: "Sign Out", icon: "rectangle.portrait.and.arrow.right")
            }
            .buttonStyle(SettingsRailStyle(selected: false, glide: railGlide, danger: true))
            .accessibilityIdentifier("settings-sign-out")
        }
    }

    private var current: SettingsRoute { path.last ?? category }

    private var paneContent: some View {
        ZStack(alignment: .topLeading) {
            SettingsDestination(route: current)
                .id(PaneKey(category: category, path: path))
                .transition(motion.transition(reduced: reduced))
        }
    }

    private func link(_ route: SettingsRoute, _ title: String, _ icon: String) -> some View {
        Button { enterPane() } label: { SettingsRailItem(title: title, icon: icon) }
            .buttonStyle(SettingsRailStyle(selected: category == route, glide: railGlide))
            .accessibilityAddTraits(category == route ? .isSelected : [])
            .focused($focus, equals: .rail(route))
            .accessibilityIdentifier("settings-\(route)")
    }

    // MARK: Moving around

    private var paneAnimation: Animation { reduced ? TVMotion.reducedFade : TVMotion.settingsPage }

    /// Focus moved to another category: its page replaces the pane's, rising a little from
    /// the side focus came from.
    private func show(category route: SettingsRoute) {
        change(.category(down: route.railOrder >= category.railOrder)) {
            category = route
            path = []
        }
    }

    /// Select on a category: into its page, on the first row that opens something, or the
    /// first row. With one of its choice pages open, back to the category's own page, on the
    /// row that opened it.
    private func enterPane() {
        if let opened = path.first {
            change(.pop) { path = [] }
            settle { focus = .row(opened) }
            return
        }
        focus = Self.firstRow[category].map { .row($0) } ?? .item(category, 0)
    }

    private func open(_ route: SettingsRoute) {
        // The choice page puts focus on the choice in use itself, once it is on screen.
        // A second press while the page is still coming in mustn't stack it twice, or Back
        // would need two presses to leave it.
        change(.push) { if path.last != route { path.append(route) } }
        settle { if let first = Self.firstRow[route] { focus = .row(first) } }
    }

    /// Back inside the pane: out of a choice page to the row that opened it, or from a
    /// category's page to the category.
    private func back() {
        guard let last = path.last else {
            // A second quick Back, while the choice page is still sliding out: its landing
            // would pull focus back onto the row, and this press would be lost.
            landing?.cancel()
            settling = false
            focus = .rail(category)
            return
        }
        // Two quick presses both see the same last page: only one pop may take it.
        change(.pop) { if path.last == last { path.removeLast() } }
        settle { focus = .row(last) }
    }

    /// Sets the motion first, so the page leaving takes the right exit too, then changes.
    private func change(_ m: PaneMotion, _ update: @escaping () -> Void) {
        motion = m
        DispatchQueue.main.async {
            withAnimation(paneAnimation, update)
        }
    }

    /// Holds category changes off while a page slides, and puts focus where it belongs once
    /// the new page is there.
    private func settle(_ land: @escaping () -> Void) {
        settling = true
        // Only the latest slide lands. Two quick presses ran two of these at once, and the
        // first one pulled focus back to its own row and let categories change mid-slide.
        landing?.cancel()
        landing = Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(60))
            if Task.isCancelled { return }
            land()
            try? await Task.sleep(for: .milliseconds(140))
            if Task.isCancelled { return }
            // Again only if it didn't take. Someone already moving down the page from there
            // was pulled back to the row they came from.
            if case .row? = focus {} else { land() }
            try? await Task.sleep(for: .milliseconds(400))
            if Task.isCancelled { return }
            settling = false
            // A move along the categories made while the page slid was held off: catch up, so
            // the page on show is always the category focus is on.
            if case .rail(let route)? = focus, route != category { show(category: route) }
        }
    }

    /// Where Select on a category puts focus.
    private static let firstRow: [SettingsRoute: SettingsRoute] = [
        .stream: .mode, .sound: .audio, .dlss: .dlssModel, .account: .picture, .debug: .displayChain,
    ]
}

extension SettingsRoute {
    /// Where a category sits on the rail, top first.
    fileprivate var railOrder: Int {
        [.stream, .sound, .playing, .dlss, .controllers, .appearance, .playtime, .about, .account].firstIndex(of: self) ?? 0
    }
}

private struct PaneKey: Hashable {
    let category: SettingsRoute
    let path: [SettingsRoute]
}

/// How the pane's page changes.
private enum PaneMotion {
    case category(down: Bool)
    case push
    case pop

    /// The page coming in comes into focus (blur clearing, a breath of scale) while the one
    /// leaving softens and goes. Its rows then arrive one after another (`SettingsReveal`).
    func transition(reduced: Bool) -> AnyTransition {
        if reduced { return .opacity }
        switch self {
        case .category(let down):
            // The rows bring the motion themselves; the page only makes way.
            return .asymmetric(
                insertion: .opacity.animation(.linear(duration: 0.01)),
                removal: .pane(y: down ? -36 : 36, scale: 1, blur: 10).animation(.easeOut(duration: 0.22))
            )
        case .push:
            return .asymmetric(insertion: .pane(x: 96, scale: 0.99, blur: 14),
                               removal: .pane(x: -72, scale: 0.98, blur: 10))
        case .pop:
            return .asymmetric(insertion: .pane(x: -96, scale: 0.99, blur: 14),
                               removal: .pane(x: 72, scale: 0.98, blur: 10))
        }
    }
}

private struct PaneState: ViewModifier {
    let opacity: Double
    let x: CGFloat
    let y: CGFloat
    let scale: CGFloat
    let blur: CGFloat

    func body(content: Content) -> some View {
        content
            .blur(radius: blur)
            .scaleEffect(scale, anchor: .top)
            .offset(x: x, y: y)
            .opacity(opacity)
    }
}

private extension AnyTransition {
    static func pane(x: CGFloat = 0, y: CGFloat = 0, scale: CGFloat, blur: CGFloat) -> AnyTransition {
        .modifier(active: PaneState(opacity: 0, x: x, y: y, scale: scale, blur: blur),
                  identity: PaneState(opacity: 1, x: 0, y: 0, scale: 1, blur: 0))
    }
}

/// A row arriving on a page that has just come in: a moment after the one above it, it
/// fades up out of a soft blur. Ten rows in, the rest arrive together.
private struct SettingsReveal: ViewModifier {
    let order: Int
    @Environment(\.tvReduceMotion) private var reduced
    @State private var shown = false

    func body(content: Content) -> some View {
        let on = shown || reduced
        content
            // Never quite invisible, so focus can land on a row while it arrives.
            .opacity(on ? 1 : 0.02)
            .blur(radius: on ? 0 : 8)
            .offset(y: on ? 0 : 44)
            .onAppear {
                guard !reduced, !shown else { return }
                let delay = 0.06 + Double(min(order, 10)) * 0.055
                withAnimation(TVMotion.settingsRow.delay(delay)) { shown = true }
            }
    }
}

extension View {
    fileprivate func settingsReveal(_ order: Int) -> some View { modifier(SettingsReveal(order: order)) }
}

/// What a page inside the pane needs from Settings: a way to open another page, and focus.
struct SettingsNav {
    let open: (SettingsRoute) -> Void
    /// The category and the pages open inside it, now.
    let page: () -> [SettingsRoute]
    let focus: FocusState<SettingsFocus?>.Binding
}

private struct SettingsNavKey: EnvironmentKey {
    static let defaultValue: SettingsNav? = nil
}

extension EnvironmentValues {
    var settingsNav: SettingsNav? {
        get { self[SettingsNavKey.self] }
        set { self[SettingsNavKey.self] = newValue }
    }
}

// MARK: Rail

/// One category on the left: its symbol and its name.
private struct SettingsRailItem: View {
    let title: String
    let icon: String

    var body: some View {
        HStack(spacing: 20) {
            Image(systemName: icon)
                .font(TVType.callout.weight(.semibold))
                .frame(width: 44)
                .accessibilityHidden(true)
            Text(title).lineLimit(1)
        }
    }
}

/// The account: its picture, its name and its plan.
private struct AccountRailItem: View {
    @EnvironmentObject private var app: AppModel

    var body: some View {
        HStack(spacing: 20) {
            TVPortrait(size: 52).padding(.horizontal, -4)
            VStack(alignment: .leading, spacing: 0) {
                Text(app.profile?.name ?? "Account").lineLimit(1)
                if let plan = app.membership?.tier ?? app.profile?.tier {
                    Text(plan).font(TVType.detail).opacity(0.66).lineLimit(1)
                }
            }
        }
        .padding(.vertical, 8)
    }
}

/// How much play time is left of the month's, over a bar.
private struct HoursLeft: View {
    @EnvironmentObject private var app: AppModel

    var body: some View {
        if let m = app.membership, m.unlimited || m.hoursLeft != nil {
            VStack(alignment: .leading, spacing: 12) {
                HStack(alignment: .firstTextBaseline) {
                    Text(m.unlimited ? "Unlimited play time" : "\(PlaytimeFormat.left(hours: m.hoursLeft ?? 0)) left")
                        .foregroundStyle(TVColor.primary)
                    Spacer(minLength: TVTokens.small)
                    if let whole = m.hoursTotal, !m.unlimited {
                        Text("of \(Int(whole.rounded())) h").foregroundStyle(TVColor.tertiary)
                    }
                }
                .font(TVType.detail.weight(.semibold))
                .lineLimit(1)
                if let whole = m.hoursTotal, whole > 0, let left = m.hoursLeft, !m.unlimited {
                    let share = min(1, max(0, left / whole))
                    GeometryReader { geo in
                        ZStack(alignment: .leading) {
                            Capsule().fill(Color.white.opacity(0.16))
                            Capsule().fill(share < 0.1 ? TVColor.low : Color.white.opacity(0.88))
                                .frame(width: max(8, geo.size.width * share))
                        }
                    }
                    .frame(height: 8)
                }
            }
            .accessibilityElement(children: .combine)
            .accessibilityIdentifier("settings-hours")
        }
    }
}

/// How a category moves: quiet at rest, a soft fill while its page is on show (so it's
/// clear which page focus is in), and the white platter under focus, on the same spring as
/// every other row.
private struct SettingsRailStyle: ButtonStyle {
    let selected: Bool
    let glide: Namespace.ID
    /// Red, but only once it has focus.
    var danger = false

    func makeBody(configuration: Configuration) -> some View {
        RailBody(configuration: configuration, selected: selected, glide: glide, danger: danger)
    }

    private struct RailBody: View {
        let configuration: ButtonStyleConfiguration
        let selected: Bool
        let glide: Namespace.ID
        let danger: Bool
        @Environment(\.isFocused) private var focused
        @Environment(\.tvReduceMotion) private var reduced

        var body: some View {
            let shape = RoundedRectangle(cornerRadius: SettingsMetrics.railRadius, style: .continuous)
            let lifted = focused && !reduced
            configuration.label
                .font(TVType.body.weight(focused || selected ? .semibold : .regular))
                .foregroundStyle(focused ? (danger ? TVColor.dangerInk : TVColor.ink) : (selected ? TVColor.primary : TVColor.secondary))
                .environment(\.tvOnPlatter, focused)
                .padding(.horizontal, SettingsMetrics.railItemInset)
                .frame(maxWidth: .infinity, minHeight: SettingsMetrics.railRowHeight, alignment: .leading)
                .background {
                    ZStack {
                        // One fill, handed from category to category, so it slides down
                        // the rail under focus instead of blinking out and in.
                        if selected {
                            shape.fill(Color.white.opacity(0.12))
                                .matchedGeometryEffect(id: "selection", in: glide)
                        }
                        shape.fill(TVColor.platter)
                            .opacity(focused ? 1 : 0)
                            .shadow(color: .black.opacity(lifted ? 0.5 : 0), radius: lifted ? 26 : 0, y: lifted ? 14 : 0)
                    }
                }
                .contentShape(shape)
                .scaleEffect(lifted ? (configuration.isPressed ? 1.0 : 1.05) : 1)
                .zIndex(focused ? 1 : 0)
                .animation(reduced ? TVMotion.reducedFade : TVMotion.lift, value: focused)
                .animation(reduced ? nil : .spring(duration: 0.2, bounce: 0), value: configuration.isPressed)
        }
    }
}

// MARK: Layout

/// One Settings page, as it sits on the pane: its name and a line about it at the top, then
/// its groups. Every text edge (title, group headers, row titles, notes) lines up; a focused
/// row's platter reaches past that edge on both sides, as the system's rows do.
struct SettingsPage<Content: View>: View {
    /// The page's SF Symbol. Pages still name one, but it isn't drawn.
    let symbol: String?
    let title: String
    var summary: String?
    @ViewBuilder let content: () -> Content

    var body: some View {
        if #available(tvOS 18.0, *) {
            ScrollView(.vertical) {
                VStack(alignment: .leading, spacing: SettingsMetrics.groupGap) {
                    header.settingsReveal(0)
                    Group(sections: content()) { sections in
                        ForEach(Array(sections.enumerated()), id: \.element.id) { index, section in
                            // Each group starts its rows a beat after the previous group's
                            // first row, so a long page doesn't wait on its first group.
                            SettingsGroupView(section: section, firstOrder: 1 + index * 2)
                        }
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, SettingsMetrics.paneInsetX)
                .padding(.top, SettingsMetrics.paneInsetTop)
                // Clear of where the page fades out.
                .padding(.bottom, SettingsMetrics.paneInsetTop * 2)
            }
            .scrollClipDisabled()
            .buttonStyle(SettingsRowStyle())
        } else {
            List {
                header.listRowBackground(Color.clear)
                content()
            }
            .buttonStyle(SettingsRowStyle())
        }
    }

    @ViewBuilder private var header: some View {
        if !title.isEmpty || summary != nil {
            VStack(alignment: .leading, spacing: 12) {
                if !title.isEmpty {
                    Text(title)
                        .font(TVType.section)
                        .foregroundStyle(TVColor.primary)
                        .lineLimit(1)
                        .minimumScaleFactor(0.8)
                        .accessibilityAddTraits(.isHeader)
                }
                if let summary {
                    Text(summary)
                        .font(TVType.callout)
                        .foregroundStyle(TVColor.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
        }
    }
}

/// The measurements Settings shares, at the 1920 × 1080 point stage. Inside the safe area
/// the categories take 420 points, then a gap, then the page the rest, with its text column
/// 32 points in from the edge of its groups.
enum SettingsMetrics {
    static let railWidth: CGFloat = 420
    /// From a platter's edge to its symbol.
    static let railItemInset: CGFloat = 22
    static let railRowHeight: CGFloat = 63
    static let railRadius: CGFloat = 20
    /// Between the categories of one group, and what more there is between groups.
    static let railGap: CGFloat = 4
    static let railBreak: CGFloat = 16
    static let paneGap: CGFloat = 72
    static let paneInsetX: CGFloat = platterOutset + 8
    static let paneInsetTop: CGFloat = 40
    /// How far a focused row's platter reaches past the text edge on each side.
    static let platterOutset: CGFloat = 28
    static let rowHeight: CGFloat = 78
    static let groupGap: CGFloat = 40
    /// Below the tab bar.
    static let top: CGFloat = 24
    static let radius: CGFloat = 18
    /// A group's own surface, concentric with the platters in it.
    static let groupInset: CGFloat = 6
    static let groupRadius: CGFloat = 24
}

/// One group of a page: its header, its rows and its note, all on the column's text edge.
@available(tvOS 18.0, *)
private struct SettingsGroupView: View {
    let section: SectionConfiguration
    var firstOrder = 1

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            if !section.header.isEmpty {
                ForEach(section.header) { $0 }
                    .font(TVType.caption.weight(.semibold))
                    .foregroundStyle(TVColor.tertiary)
                    .textCase(nil)
                    .padding(.bottom, 18)
                    .settingsReveal(firstOrder)
            }
            VStack(alignment: .leading, spacing: 0) {
                ForEach(Array(section.content.enumerated()), id: \.element.id) { index, row in
                    row
                        .font(TVType.body)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .settingsReveal(firstOrder + index)
                }
            }
            // One surface for the whole group, so a list is one calm thing.
            .background {
                if !section.containerValues.settingsBare {
                    SettingsGroupSurface()
                        .padding(.horizontal, -SettingsMetrics.platterOutset - SettingsMetrics.groupInset)
                        .padding(.vertical, -SettingsMetrics.groupInset)
                        .settingsReveal(firstOrder)
                }
            }
            if !section.footer.isEmpty {
                ForEach(section.footer) { $0 }
                    .font(TVType.detail)
                    .foregroundStyle(TVColor.tertiary)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, 18)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

@available(tvOS 18.0, *)
extension ContainerValues {
    /// The group holds no rows, so nothing lies under it.
    @Entry var settingsBare = false
}

extension View {
    /// For a group that is a header or a pair of buttons rather than a list.
    @ViewBuilder func settingsBare() -> some View {
        if #available(tvOS 18.0, *) { containerValue(\.settingsBare, true) } else { self }
    }
}

/// What a group's rows lie on: a quiet lighter fill, with no edge.
struct SettingsGroupSurface: View {
    @Environment(\.tvReduceTransparency) private var opaque

    var body: some View {
        RoundedRectangle(cornerRadius: SettingsMetrics.groupRadius, style: .continuous)
            .fill(Color.white.opacity(opaque ? 0.1 : 0.075))
    }
}

/// How every Settings row moves, the way a focused row moves in tvOS Settings. The row's
/// text stays on the column's text edge. Under focus, a light platter lifts out past that
/// edge on both sides with a soft shadow under it, the whole row grows a little, and the
/// text turns dark with the platter. The row losing focus settles back on the same spring,
/// so focus travels down a page as one continuous motion. A press pushes the row in.
struct SettingsRowStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        SettingsRowBody(configuration: configuration)
    }
}

private struct SettingsRowBody: View {
    let configuration: ButtonStyleConfiguration
    @Environment(\.isFocused) private var focused
    @Environment(\.isEnabled) private var enabled
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: SettingsMetrics.radius, style: .continuous)
        let lifted = focused && !reduced
        configuration.label
            .font(TVType.body.weight(focused ? .semibold : .regular))
            .foregroundStyle(focused ? TVColor.ink : TVColor.primary,
                             focused ? TVColor.inkSecondary : TVColor.tertiary,
                             focused ? TVColor.inkTertiary : Color(white: 0.36))
            // For the text, which doesn't take its second level from the line above.
            .environment(\.tvOnPlatter, focused)
            .padding(.vertical, 14)
            .frame(maxWidth: .infinity, minHeight: SettingsMetrics.rowHeight, alignment: .leading)
            .padding(.horizontal, SettingsMetrics.platterOutset)
            .background {
                shape.fill(TVColor.platter)
                    .opacity(focused ? 1 : 0)
                    .shadow(color: .black.opacity(lifted ? 0.5 : 0), radius: lifted ? 26 : 0, y: lifted ? 14 : 0)
            }
            .contentShape(shape)
            .scaleEffect(lifted ? (configuration.isPressed ? 1.0 : 1.03) : 1)
            // The platter reaches past the text edge; the text stays on it.
            .padding(.horizontal, -SettingsMetrics.platterOutset)
            .zIndex(focused ? 1 : 0)
            .opacity(enabled ? 1 : 0.4)
            .animation(reduced ? TVMotion.reducedFade : TVMotion.lift, value: focused)
            .animation(reduced ? nil : .spring(duration: 0.2, bounce: 0), value: configuration.isPressed)
    }
}

extension View {
    /// Lets Settings move focus to this row, to put it back here after Back.
    func settingsFocus(_ target: SettingsFocus) -> some View {
        modifier(SettingsFocusModifier(target: target))
    }
}

private struct SettingsFocusModifier: ViewModifier {
    let target: SettingsFocus
    @Environment(\.settingsNav) private var nav

    func body(content: Content) -> some View {
        if let nav {
            content.focused(nav.focus, equals: target)
        } else {
            content
        }
    }
}

/// A list row: an optional symbol, a title, and the current value at the end.
struct SettingsRow: View {
    let title: String
    var icon: String?
    var value: String?
    var detail: String?
    /// For a row that opens another page.
    var chevron = false
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        HStack(spacing: TVTokens.group) {
            if let icon {
                Image(systemName: icon).frame(width: 44).accessibilityHidden(true)
            }
            VStack(alignment: .leading, spacing: 4) {
                Text(title)
                if let detail {
                    Text(detail).font(TVType.detail).foregroundStyle(.rowSecondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            Spacer(minLength: TVTokens.group)
            if let value {
                Text(value).foregroundStyle(.rowSecondary).lineLimit(1)
                    .contentTransition(.interpolate)
                    .animation(reduced ? nil : .smooth(duration: 0.3), value: value)
            }
            if chevron {
                Image(systemName: "chevron.forward")
                    .font(TVType.callout.weight(.semibold))
                    .foregroundStyle(.tertiary)
                    .accessibilityHidden(true)
            }
        }
    }
}

/// A setting that is on or off, as a row with a switch.
struct SettingsToggleRow: View {
    let title: String
    var detail: String?
    @Binding var isOn: Bool

    var body: some View {
        Button { isOn.toggle() } label: {
            HStack(spacing: 0) {
                SettingsRow(title: title, detail: detail)
                TVSwitch(isOn: isOn)
            }
        }
        .accessibilityValue(isOn ? "On" : "Off")
    }
}

/// White when on, with the knob gone over; no colour, and clear from across a room.
struct TVSwitch: View {
    let isOn: Bool
    @Environment(\.tvOnPlatter) private var onPlatter
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        Capsule()
            .fill(onPlatter ? Color(white: isOn ? 0.09 : 0.66) : Color.white.opacity(isOn ? 0.92 : 0.2))
            .frame(width: 74, height: 44)
            .overlay(alignment: isOn ? .trailing : .leading) {
                Circle()
                    .fill(onPlatter ? Color.white : Color(white: isOn ? 0.1 : 0.86))
                    .padding(5)
            }
            .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.32, dampingFraction: 0.78), value: isOn)
            .accessibilityHidden(true)
    }
}

/// A list of choices with a checkmark on the one in use. Choosing one keeps the list open,
/// so the person sees it took; Back returns to the row that opened it.
struct ChoiceList<Value: Hashable>: View {
    let symbol: String
    let title: String
    let options: [Value]
    let label: (Value) -> String
    /// A word or two at the end of a choice's row, such as "Software". Keep it short: it's a
    /// tag, not an explanation.
    var detail: (Value) -> String? = { _ in nil }
    /// Why a choice can't be used here, in a few words at the end of its row. Blocked
    /// choices can't be focused.
    var blocked: (Value) -> String? = { _ in nil }
    @Binding var selection: Value
    @Environment(\.settingsNav) private var nav

    var body: some View {
        SettingsPage(symbol: symbol, title: title) {
            Section {
                ForEach(Array(options.enumerated()), id: \.element) { index, option in
                    let reason = blocked(option)
                    Button {
                        selection = option
                    } label: {
                        HStack(spacing: TVTokens.medium) {
                            Text(label(option))
                            Spacer(minLength: TVTokens.group)
                            if let note = reason ?? detail(option) {
                                Text(note)
                                    .font(TVType.callout)
                                    .foregroundStyle(.rowSecondary)
                                    .lineLimit(1)
                            }
                            Image(systemName: "checkmark")
                                .fontWeight(.semibold)
                                .opacity(option == selection ? 1 : 0)
                                .accessibilityHidden(true)
                        }
                    }
                    .disabled(reason != nil)
                    .accessibilityAddTraits(option == selection ? .isSelected : [])
                    .settingsFocus(.choice(index))
                }
            }
        }
        .task {
            // The choice in use has focus when the page opens. Asked a few times, because
            // the page is still sliding in and the focus engine may not take it at once.
            guard let nav, let target = landing else { return }
            let mine = nav.page()
            for wait in [80, 160, 320, 400] {
                try? await Task.sleep(for: .milliseconds(wait))
                // Back was pressed already: this page is still sliding out, and asking now
                // would pull focus into it.
                if Task.isCancelled || nav.page() != mine { return }
                if case .choice? = nav.focus.wrappedValue { return }
                nav.focus.wrappedValue = .choice(target)
            }
        }
    }

    /// Where focus lands: the choice in use, or the first one that can be chosen.
    private var landing: Int? {
        options.firstIndex { $0 == selection && blocked($0) == nil }
            ?? options.firstIndex { blocked($0) == nil }
    }
}

// MARK: Pages

private struct SettingsDestination: View {
    let route: SettingsRoute
    @EnvironmentObject private var settings: Settings
    @EnvironmentObject private var app: AppModel

    var body: some View {
        switch route {
        case .stream: streamPage
        case .dlss: dlssPage
        case .sound: soundPage
        case .playing: playingPage
        case .appearance: appearancePage
        case .picture: PicturePage()
        case .controllers: ControllerStatusView()
        case .account: accountPage
        case .playtime: PlaytimePage()
        case .about: aboutPage
        case .mode:
            ChoiceList(
                symbol: "rectangle.on.rectangle", title: "Resolution",
                options: Resolution.allCases, label: { $0.label },
                // Judged at 60 fps; a faster rate that doesn't fit drops back to 60 below.
                blocked: { r in
                    let v = Capabilities.check(StreamMode(resolution: r, fps: 60), membership: app.membership)
                    return v.blocked ? v.note ?? "Unavailable" : nil
                },
                selection: Binding(
                    get: { settings.mode.resolution },
                    set: { r in
                        let wanted = StreamMode(resolution: r, fps: settings.mode.fps)
                        let fits = !Capabilities.check(wanted, membership: app.membership).blocked
                        settings.mode = fits ? wanted : StreamMode(resolution: r, fps: 60)
                    }
                )
            )
        case .fps:
            ChoiceList(
                symbol: "speedometer", title: "Frame Rate",
                options: Array(StreamMode.rates.reversed()), label: { "\($0) fps" },
                blocked: { fps in
                    let v = Capabilities.check(StreamMode(resolution: settings.mode.resolution, fps: fps), membership: app.membership)
                    return v.blocked ? v.note ?? "Unavailable" : nil
                },
                selection: Binding(
                    get: { settings.mode.fps },
                    set: { settings.mode = StreamMode(resolution: settings.mode.resolution, fps: $0) }
                )
            )
        case .codec:
            ChoiceList(
                symbol: "film.stack", title: "Video Codec",
                options: CodecChoice.allCases, label: \.label,
                detail: { $0 == .av1 && !HardwareDecoders.av1Hardware ? "Software" : nil },
                selection: $settings.codec
            )
        case .bitrate:
            ChoiceList(
                symbol: "speedometer", title: "Bitrate",
                options: Settings.bitrates, label: Settings.bitrateLabel,
                selection: $settings.bitrateChoice
            )
        case .region:
            ChoiceList(
                symbol: "globe", title: "Server Location",
                options: [""] + app.regions.map(\.name), label: { $0.isEmpty ? "Automatic" : $0 },
                // A saved location that is no longer offered streams as Automatic, so that is
                // the choice in use.
                selection: Binding(
                    get: { app.regions.contains { $0.name == settings.region } ? settings.region : "" },
                    set: { settings.region = $0 }
                )
            )
        case .dlssModel:
            ChoiceList(symbol: "cpu", title: "DLSS Model", options: DlssModel.allCases, label: \.label,
                       selection: $settings.dlssModel)
        case .dlssQuality:
            ChoiceList(symbol: "dial.medium", title: "DLSS Quality", options: DlssQuality.allCases, label: \.label,
                       selection: $settings.dlssQuality)
        case .dlssRays:
            ChoiceList(symbol: "light.max", title: "Ray Reconstruction", options: [false, true],
                       label: { $0 ? "Recommended model" : "Game\u{2019}s choice" },
                       detail: { $0 ? "Performance or Ultimate" : nil },
                       selection: $settings.dlssRays)
        case .dlssFrames:
            ChoiceList(symbol: "square.stack.3d.up", title: "Frame Generation", options: DlssFrames.allCases, label: \.label,
                       detail: { $0.multiplier > 0 ? "Ultimate, RTX 5080" : nil },
                       selection: $settings.dlssFrames)
        case .debug:
            DebugPage()
        case .launchLog:
            LaunchLogPage()
        case .idle:
            ChoiceList(
                symbol: "hourglass", title: "End Idle Sessions",
                options: IdleClock.choices, label: { IdleClock.label($0) },
                detail: { $0 == IdleClock.standard ? "Default" : nil },
                selection: $settings.idleMinutes
            )
        case .audio:
            ChoiceList(
                symbol: "hifispeaker", title: "Surround Sound",
                options: AudioLayout.allCases, label: \.label,
                // Only the native stream carries surround. 1080p at 60 fps and below come
                // from the TV client's, in stereo.
                detail: { layout in
                    let m = settings.mode
                    let native = NativeRequest.wanted(width: m.width, height: m.height, fps: m.fps)
                    return !native && [.surround51, .surround71].contains(layout) ? "1440p or 120 fps" : nil
                },
                selection: $settings.audioLayout
            )
        case .displayChain:
            DisplayChainPage()
        case .sendLog:
            SendLogPage()
        case .api:
            APIPage()
        }
    }

    /// How this page's rows open their pages (set by `SettingsView`).
    @Environment(\.settingsNav) private var nav

    private func link(_ route: SettingsRoute, _ title: String, value: String) -> some View {
        Button { nav?.open(route) } label: { SettingsRow(title: title, value: value, chevron: true) }
            .settingsFocus(.row(route))
            .accessibilityIdentifier("settings-\(route)")
    }

    @ViewBuilder private var streamPage: some View {
        SettingsPage(symbol: "play.tv", title: "Stream") {
            Section("Picture") {
                link(.mode, "Resolution", value: settings.mode.resolution.label)
                link(.fps, "Frame Rate", value: "\(settings.mode.fps) fps")
            }
            Section("Connection") {
                link(.bitrate, "Bitrate", value: Settings.bitrateLabel(settings.bitrateChoice))
                link(.codec, "Video Codec", value: settings.codec.label)
                if !app.regions.isEmpty {
                    link(.region, "Server Location", value: settings.regionLabel(app.regions))
                }
            }
        }
    }

    @ViewBuilder private var soundPage: some View {
        SettingsPage(symbol: "speaker.wave.2", title: "Sound") {
            Section {
                link(.audio, "Surround Sound", value: settings.audioLayout.label)
            }
        }
    }

    @ViewBuilder private var playingPage: some View {
        SettingsPage(symbol: "chart.bar", title: "While Playing") {
            Section("Screen") {
                Button { settings.cycleStats() } label: {
                    SettingsRow(title: "Stats", value: settings.statsLabel)
                }
                .settingsFocus(.item(.playing, 0))
                .accessibilityValue(settings.statsLabel)
                .accessibilityIdentifier("settings-show-stats")
                Button { settings.statsCorner = settings.statsCorner.next } label: {
                    SettingsRow(title: "Stats Position", value: settings.statsCorner.label)
                }
                .accessibilityValue(settings.statsCorner.label)
                .accessibilityIdentifier("settings-stats-position")
            }
            Section("Session") {
                SettingsToggleRow(title: "Save Game Settings", detail: "Graphics changes you make in a game are there next time",
                                  isOn: $settings.saveGameSettings)
                    .accessibilityIdentifier("settings-save-game")
                Button { nav?.open(.idle) } label: {
                    SettingsRow(title: "End Idle Sessions", value: settings.idleMinutes > 0 ? "After \(IdleClock.label(settings.idleMinutes))" : "Off",
                                detail: "Ends a game you have left alone, to save playtime", chevron: true)
                }
                .settingsFocus(.row(.idle))
                .accessibilityIdentifier("settings-idle")
            }
        }
    }

    @ViewBuilder private var appearancePage: some View {
        SettingsPage(symbol: "paintpalette", title: "Appearance") {
            Section {
                SettingsToggleRow(title: "Dynamic Background", detail: "Matches the game you\u{2019}re looking at",
                                  isOn: $settings.dynamicBackground)
                    .settingsFocus(.item(.appearance, 0))
                    .accessibilityIdentifier("settings-dynamic-background")
            }
        }
    }

    @ViewBuilder private var dlssPage: some View {
        SettingsPage(symbol: "arrow.up.left.and.arrow.down.right", title: "DLSS") {
            Section {
                link(.dlssModel, "Model", value: settings.dlssModel.label)
                link(.dlssQuality, "Quality", value: settings.dlssQuality.label)
                link(.dlssRays, "Ray Reconstruction", value: settings.dlssRays ? "Recommended model" : "Game\u{2019}s choice")
                link(.dlssFrames, "Frame Generation", value: settings.dlssFrames.label)
            }
        }
    }

    @ViewBuilder private var accountPage: some View {
        SettingsPage(symbol: "person.crop.circle", title: "Account") {
            Section("Profile") {
                Button { nav?.open(.picture) } label: {
                    HStack(spacing: TVTokens.group) {
                        TVPortrait(size: 88)
                        SettingsRow(title: app.profile?.name ?? "Unavailable", value: "Choose Picture", chevron: true)
                    }
                    .padding(.vertical, 6)
                }
                .settingsFocus(.row(.picture))
                .accessibilityIdentifier("settings-picture")
                if let email = app.profile?.email, !email.isEmpty {
                    ValueRow(title: "Email", value: email)
                }
            }
            Section("Membership") {
                ValueRow(title: "Plan", value: app.membership?.tier ?? app.profile?.tier ?? "Unavailable")
                ValueRow(title: "Time Left This Month", value: timeLeft)
                if let best = app.membership?.modes.first {
                    ValueRow(title: "Best Stream", value: "\(Self.lines(best.height)) at \(best.fps) fps")
                }
            }
            Section("Library") {
                ValueRow(title: "Games", value: app.library.count.formatted())
                ReloadRow()
            }
        }
    }

    /// 2160 → "4K", 1440 → "1440p".
    private static func lines(_ height: Int) -> String {
        height >= 2160 ? "4K" : "\(height)p"
    }

    private var timeLeft: String {
        guard let m = app.membership else { return "Unavailable" }
        if m.unlimited { return "Unlimited" }
        guard let h = m.hoursLeft else { return "Unavailable" }
        // The same words as the Playtime page, the game page and the in-game menu.
        return PlaytimeFormat.left(hours: h)
    }

    /// The app, its build, and the Apple TV it runs on.
    @ViewBuilder private var aboutPage: some View {
        SettingsPage(symbol: nil, title: "") {
            Section {
                AboutHeader()
            }
            .settingsBare()
            Section("Kumori") {
                ValueRow(title: "Build", value: BuildInfo.current.build)
                    .settingsFocus(.item(.about, 0))
                ValueRow(title: "Commit", value: BuildInfo.current.commit)
            }
            Section("This Apple TV") {
                ValueRow(title: "Model", value: DeviceInfo.model)
                ValueRow(title: "tvOS", value: UIDevice.current.systemVersion)
                ValueRow(title: "Resolution", value: DisplayInfo.resolution)
                ValueRow(title: "Refresh Rate", value: DisplayInfo.refresh)
                ValueRow(title: "Hardware Decoding", value: HardwareDecoders.describe)
            }
            Section("Service") {
                ValueRow(title: "Streams From", value: "GeForce NOW")
                ValueRow(title: "Server Location", value: settings.regionLabel(app.regions))
                Button { nav?.open(.debug) } label: { SettingsRow(title: "Debug", chevron: true) }
                    .settingsFocus(.row(.debug))
                    .accessibilityIdentifier("settings-debug")
            }
            Section("Legal") {
                // A row, so the remote can reach it: as plain text under the last row it could
                // stay below the edge with no way to scroll to it.
                Button {} label: {
                    Text("Kumori is an independent app. It is not made, endorsed or supported by NVIDIA. GeForce NOW is a trademark of NVIDIA Corporation.")
                        .font(TVType.caption)
                        .foregroundStyle(.rowSecondary)
                        .multilineTextAlignment(.leading)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .accessibilityIdentifier("settings-legal")
            }
        }
    }
}

/// A label and its value as a row the remote can move through. It does nothing when pressed.
private struct ValueRow: View {
    let title: String
    let value: String

    var body: some View {
        Button {} label: { SettingsRow(title: title, value: value) }
            .accessibilityElement(children: .combine)
    }
}

/// Reads the library again, and says how that went. Not disabled while it runs: a focused
/// row turning disabled throws focus out of the page.
private struct ReloadRow: View {
    private enum Phase { case idle, running, done, failed }
    @EnvironmentObject private var app: AppModel
    @State private var phase = Phase.idle

    var body: some View {
        Button(action: reload) {
            SettingsRow(title: "Reload Library", icon: "arrow.clockwise", value: note)
        }
        .accessibilityValue(note ?? "")
        .accessibilityIdentifier("settings-reload")
    }

    private var note: String? {
        switch phase {
        case .idle: return nil
        case .running: return "Reloading\u{2026}"
        case .done: return "Up to date"
        case .failed: return "Couldn\u{2019}t reload"
        }
    }

    private func reload() {
        guard phase != .running else { return }
        phase = .running
        Task { @MainActor in
            await app.load()
            phase = app.problem == nil ? .done : .failed
        }
    }
}

/// The top of About: the icon, the name and the version.
private struct AboutHeader: View {
    var body: some View {
        HStack(spacing: 32) {
            Image("Icon")
                .resizable()
                .scaledToFill()
                .frame(width: 136, height: 136)
                .clipShape(RoundedRectangle(cornerRadius: 30, style: .continuous))
                .shadow(color: .black.opacity(0.4), radius: 20, y: 10)
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 6) {
                Text("Kumori")
                    .font(TVType.section)
                    .foregroundStyle(TVColor.primary)
                    .accessibilityAddTraits(.isHeader)
                Text("Version \(BuildInfo.current.version)")
                    .font(TVType.callout)
                    .foregroundStyle(TVColor.tertiary)
            }
        }
        .padding(.vertical, 8)
        .accessibilityElement(children: .combine)
    }
}

/// The output this Apple TV is set to.
enum DisplayInfo {
    /// "4K", "1080p".
    static var resolution: String {
        let lines = Int(UIScreen.main.nativeBounds.height)
        switch lines {
        case 2160...: return "4K"
        case 1440..<2160: return "1440p"
        case 1080..<1440: return "1080p"
        default: return "\(lines)p"
        }
    }

    /// "60 Hz".
    static var refresh: String { "\(UIScreen.main.maximumFramesPerSecond) Hz" }

    /// "4K at 60 Hz".
    static var summary: String { "\(resolution) at \(refresh)" }
}

/// The Apple TV this runs on.
enum DeviceInfo {
    /// "Apple TV 4K (3rd generation)", from the hardware identifier.
    static let model: String = {
        var info = utsname()
        uname(&info)
        let id = withUnsafeBytes(of: &info.machine) { raw in
            String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
        }
        let names = [
            "AppleTV5,3": "Apple TV HD",
            "AppleTV6,2": "Apple TV 4K (1st generation)",
            "AppleTV11,1": "Apple TV 4K (2nd generation)",
            "AppleTV14,1": "Apple TV 4K (3rd generation)",
            "AppleTV18,1": "Apple TV 4K (4th generation)",
        ]
        if let name = names[id] { return name }
        if id.hasPrefix("AppleTV") { return "Apple TV (\(id))" }
        return "Apple TV Simulator"
    }()
}

extension Settings {
    /// The server location as shown: "Automatic" when none is chosen, or when the chosen one
    /// is no longer offered (a stream then picks automatically too).
    func regionLabel(_ regions: [Region]) -> String {
        if region.isEmpty { return "Automatic" }
        if !regions.isEmpty, !regions.contains(where: { $0.name == region }) { return "Automatic" }
        return region
    }
}
