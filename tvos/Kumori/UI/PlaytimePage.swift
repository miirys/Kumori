import SwiftUI

/// Settings › Playtime: what has been played on GeForce NOW, on every device. The month at a
/// glance on top, then day by day, or the games by hours, as one list that goes on for as long as
/// there is more. There are no pages to turn: focus only ever moves down the list and back up.
struct PlaytimePage: View {
    @EnvironmentObject private var app: AppModel
    @Environment(\.tvReduceMotion) private var reduced
    @State private var byGame = false
    @State private var expanded: String?
    /// How many rows are made. More are added well before focus gets to the end of them.
    @State private var rows = Self.batch
    /// Whether the list on show took the place of the other one, rather than came with the page.
    @State private var turned = false
    @Namespace private var glide

    private static let batch = 14

    var body: some View {
        // Worked out once for the whole page: every part of it reads the same sessions.
        let mine = local
        let here = app.playSessions.isEmpty
        let sessions = here ? mine : app.playSessions
        let totals = here ? Playtime.byGame(mine) : app.gameTotals
        SettingsPage(symbol: "clock", title: "Playtime") {
            Section {
                PlaytimeSummary(month: month, lately: lately(sessions), here: here)
            }
            // Always there, so that Select on the category has somewhere to go, and focus stays
            // where it is when the history arrives.
            Section { tabs(from: totals.isEmpty ? nil : here ? "On this Apple TV" : "On every device") }.settingsBare()
            if totals.isEmpty {
                Section {
                    Text(app.playHistoryChecked ? "No playtime yet" : "Loading your play history\u{2026}")
                        .foregroundStyle(TVColor.secondary)
                        .frame(minHeight: SettingsMetrics.rowHeight)
                }
            } else {
                Section {
                    // One list takes the other's place where it stands. Nothing slides: a list
                    // that did carried its surfaces out over the edge of the page.
                    ZStack(alignment: .topLeading) {
                        if byGame {
                            GamesList(totals: Array(totals.prefix(rows)), most: max(1, totals.first?.seconds ?? 1),
                                      reached: { more($0, made: min(rows, totals.count), of: totals.count) })
                                .transition(leaving)
                        } else {
                            let days = Playtime.byDay(sessions)
                            let shown = Playtime.pages(of: days, rows: rows).first ?? []
                            DaysList(days: shown, expanded: $expanded,
                                     reached: { more($0, made: shown.reduce(0) { $0 + $1.games.count }, of: days.reduce(0) { $0 + $1.games.count }) })
                                .transition(leaving)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .topLeading)
                    .environment(\.playtimeArrives, turned)
                }
                .settingsBare()
            }
        }
    }

    /// The old list is gone at once, as a Settings page's words are. The new one brings its own rows in.
    private var leaving: AnyTransition {
        .asymmetric(insertion: .identity, removal: .opacity.animation(.linear(duration: reduced ? 0.1 : SettingsFolds.handOver)))
    }

    /// Focus is on a row this far down. The next ones are made while they are still out of sight.
    private func more(_ row: Int, made: Int, of all: Int) {
        if row >= made - 8, made < all { rows += Self.batch }
    }

    /// The streams this Apple TV has played itself. They stand in for the account's history
    /// from NVIDIA (every device) until that has come, so the page is never empty after
    /// you've played.
    private var local: [PlayedSession] {
        guard app.playSessions.isEmpty else { return [] }
        return StreamHistory.shared.records.reversed().compactMap { r in
            let title = r.title ?? r.gameId.flatMap { id in app.library.first { $0.id == id }?.title }
            guard let title, r.seconds >= 60 else { return nil }
            return PlayedSession(title: title, start: ISODate.string(r.startedAt), seconds: r.seconds, startDate: r.startedAt)
        }
    }

    /// What the plan says about this month.
    private var month: PlaytimeSummary.Month? {
        guard let m = app.membership else { return nil }
        if m.unlimited { return .unlimited }
        guard let left = m.hoursLeft else { return nil }
        return .hours(left: max(0, left), whole: m.hoursTotal.flatMap { $0 > 0 ? $0 : nil })
    }

    private func lately(_ sessions: [PlayedSession]) -> Int {
        let since = Date().addingTimeInterval(-30 * 86400)
        return sessions.filter { ($0.startDate ?? .distantPast) >= since }.reduce(0) { $0 + $1.seconds }
    }

    /// The two lists, and at the far end of the line where what is in them comes from.
    private func tabs(from source: String?) -> some View {
        HStack(spacing: TVTokens.group) {
            HStack(spacing: 6) {
                ForEach([false, true], id: \.self) { games in
                    Button { show(byGame: games) } label: { Text(games ? "By Game" : "By Day") }
                        .buttonStyle(PlaytimeTabStyle(chosen: byGame == games, glide: glide))
                        .accessibilityAddTraits(byGame == games ? .isSelected : [])
                        .settingsFocus(.item(.playtime, games ? 1 : 0))
                        .accessibilityIdentifier(games ? "playtime-by-game" : "playtime-by-day")
                }
            }
            .padding(6)
            .background { RoundedRectangle(cornerRadius: 28, style: .continuous).fill(Color.white.opacity(0.075)) }
            .fixedSize()
            Spacer(minLength: 0)
            if let source {
                Text(source).font(TVType.caption.weight(.semibold)).foregroundStyle(TVColor.tertiary).lineLimit(1)
            }
        }
        .focusSection()
    }

    private func show(byGame games: Bool) {
        guard games != byGame else { return }
        turned = true
        withAnimation(reduced ? TVMotion.reducedFade : TVMotion.glide) {
            byGame = games
            expanded = nil
            rows = Self.batch
        }
    }
}

/// One of the two lists: a soft fill glides to the one on show, and focus brings the platter.
private struct PlaytimeTabStyle: ButtonStyle {
    let chosen: Bool
    let glide: Namespace.ID

    func makeBody(configuration: Configuration) -> some View { Face(configuration: configuration, chosen: chosen, glide: glide) }

    private struct Face: View {
        let configuration: ButtonStyleConfiguration
        let chosen: Bool
        let glide: Namespace.ID
        @Environment(\.isFocused) private var focused
        @Environment(\.tvReduceMotion) private var reduced

        var body: some View {
            let shape = RoundedRectangle(cornerRadius: 22, style: .continuous)
            let lifted = focused && !reduced
            configuration.label
                .font(TVType.callout.weight(.semibold))
                .foregroundStyle(focused ? TVColor.ink : chosen ? TVColor.primary : TVColor.secondary)
                .lineLimit(1)
                .padding(.horizontal, 36)
                .frame(minWidth: 210, minHeight: 60)
                .background {
                    if chosen { shape.fill(Color.white.opacity(0.14)).matchedGeometryEffect(id: "chosen", in: glide) }
                }
                .contentShape(shape)
                .scaleEffect(lifted ? (configuration.isPressed ? 1 : 1.03) : 1)
                .tvPlatterRow(focused, radius: 22, pressed: configuration.isPressed)
                .zIndex(focused ? 1 : 0)
                .animation(reduced ? TVMotion.reducedFade : TVMotion.lift, value: focused)
                .animation(reduced ? nil : .spring(duration: 0.2, bounce: 0), value: configuration.isPressed)
        }
    }
}

/// "142 h", "3 h 20 min", "12 min".
enum PlaytimeFormat {
    /// Time left on the plan, from NVIDIA's hours, in the words every other screen uses.
    static func left(hours: Double) -> String {
        TimeLeft(seconds: hours * 3600, unlimited: false).label
    }

    /// "None" for nothing at all: "1 min" was shown for a month without a single session.
    static func duration(_ seconds: Int) -> String {
        guard seconds > 0 else { return "None" }
        let h = seconds / 3600, m = (seconds % 3600) / 60
        if h >= 10 { return "\(h.formatted()) h" }
        if h > 0 { return m > 0 ? "\(h) h \(m) min" : "\(h) h" }
        return "\(max(1, m)) min"
    }

    static func sessions(_ n: Int) -> String { n == 1 ? "1 session" : "\(n.formatted()) sessions" }

    /// "Today", "Yesterday", "Monday 5 December". A day of another year says which.
    static func day(_ d: Date, now: Date = Date()) -> String {
        let cal = Calendar.current
        if d == .distantPast { return "Earlier" }
        if cal.isDate(d, inSameDayAs: now) { return "Today" }
        if let y = cal.date(byAdding: .day, value: -1, to: now), cal.isDate(d, inSameDayAs: y) { return "Yesterday" }
        let style = Date.FormatStyle.dateTime.weekday(.wide).day().month(.wide)
        return d.formatted(cal.isDate(d, equalTo: now, toGranularity: .year) ? style : style.year())
    }

    /// "14:10 to 18:30".
    static func hours(from a: Date?, to b: Date?) -> String {
        guard let a else { return "" }
        let start = a.formatted(date: .omitted, time: .shortened)
        guard let b, b > a else { return start }
        return "\(start) to \(b.formatted(date: .omitted, time: .shortened))"
    }
}

// MARK: Arriving

private struct PlaytimeArrivesKey: EnvironmentKey {
    static let defaultValue = false
}

extension EnvironmentValues {
    /// The list has just taken the other's place, so its rows come in one after another. With the
    /// page itself they come as every Settings page's do.
    fileprivate var playtimeArrives: Bool {
        get { self[PlaytimeArrivesKey.self] }
        set { self[PlaytimeArrivesKey.self] = newValue }
    }
}

/// A row of a list that has just come in: up out of a soft blur, by less than the room it has
/// above and below its words, so that it never shows outside its group.
private struct Arriving: ViewModifier {
    let order: Int
    @Environment(\.playtimeArrives) private var arrives
    @Environment(\.tvReduceMotion) private var reduced
    @State private var shown = false

    func body(content: Content) -> some View {
        let on = shown || reduced || !arrives || order > Self.last
        content
            .opacity(on ? 1 : 0.02)
            .blur(radius: on ? 0 : 6)
            .offset(y: on ? 0 : 10)
            .onAppear {
                guard !shown else { return }
                let rise = Animation.spring(duration: 0.42, bounce: 0).delay(0.05 + Double(min(order, Self.last)) * 0.024)
                withAnimation(arrives && !reduced ? rise : nil) { shown = true }
            }
    }

    /// Those after it are below the screen.
    private static let last = 9
}

/// A group's surface comes as the one before it goes, so there is never none and never two.
private struct ArrivingSurface: View {
    @Environment(\.playtimeArrives) private var arrives
    @State private var shown = false

    var body: some View {
        SettingsGroupSurface()
            .opacity(shown || !arrives ? 1 : 0)
            .onAppear { withAnimation(.linear(duration: SettingsFolds.handOver)) { shown = true } }
    }
}

/// What lies under a row and comes out of it. The room it takes is what is seen of it, in every
/// frame, so the rows below are moved along by its edge and nothing is ever drawn over them.
private struct Drawer<Content: View>: View {
    let open: Bool
    @ViewBuilder let content: () -> Content

    var body: some View {
        Unfolding(share: open ? 1 : 0) { VStack(alignment: .leading, spacing: 0) { content() } }
            // As wide as the group: a row in here comes out past the text edge under focus.
            .clipShape(Opening())
            .opacity(open ? 1 : 0)
            .disabled(!open)
            .accessibilityHidden(!open)
    }

    private struct Opening: Shape {
        func path(in rect: CGRect) -> Path { Path(rect.insetBy(dx: -SettingsMetrics.platterOutset - SettingsMetrics.groupInset, dy: 0)) }
    }

    private struct Unfolding: Layout {
        var share: CGFloat

        var animatableData: CGFloat {
            get { share }
            set { share = newValue }
        }

        func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
            let whole = subviews.first?.sizeThatFits(.init(width: proposal.width, height: nil)) ?? .zero
            return CGSize(width: proposal.width ?? whole.width, height: whole.height * min(1, max(0, share)))
        }

        func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
            subviews.first?.place(at: bounds.origin, anchor: .topLeading, proposal: .init(width: bounds.width, height: nil))
        }
    }
}

/// Tells how far down the list focus has come, from inside a row's button.
private struct Reached: ViewModifier {
    let row: Int
    let tell: (Int) -> Void
    @Environment(\.isFocused) private var focused

    func body(content: Content) -> some View {
        content.onChange(of: focused) { _, now in if now { tell(row) } }
    }
}

// MARK: Summary

/// The month at a glance, as the account has it: what was played and what is left on the two ends
/// of one line, over a bar. The lists below may only know this Apple TV, so none of their sums is in
/// here: beside the account's hours they read as a contradiction.
private struct PlaytimeSummary: View {
    enum Month: Equatable {
        case unlimited
        case hours(left: Double, whole: Double?)
    }

    let month: Month?
    /// Seconds in the last thirty days, for a plan that counts no hours.
    let lately: Int
    let here: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 24) {
            HStack(alignment: .firstTextBaseline, spacing: TVTokens.group) {
                switch month {
                case .hours(let left, let whole?):
                    large(hours(max(0, whole - left)), "played this month", .leading)
                    Spacer(minLength: 0)
                    large(hours(left), "left of \(hours(whole))", .trailing)
                case .hours(let left, nil):
                    large(hours(left), "left this month", .leading)
                case .unlimited, nil:
                    large(PlaytimeFormat.duration(lately), here ? "last 30 days on this Apple TV" : "last 30 days", .leading)
                    if month == .unlimited {
                        Spacer(minLength: 0)
                        large("Unlimited", "play time", .trailing)
                    }
                }
            }
            if case .hours(let left, let whole?)? = month {
                bar(min(1, max(0, whole - left) / whole), low: left / whole < 0.1)
            }
        }
        .padding(.vertical, 24)
        .frame(maxWidth: .infinity, alignment: .leading)
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier("playtime-summary")
    }

    private func hours(_ h: Double) -> String { PlaytimeFormat.duration(Int(h * 3600)) }

    private func large(_ value: String, _ label: String, _ side: HorizontalAlignment) -> some View {
        VStack(alignment: side, spacing: 2) {
            Text(value).font(TVType.title.monospacedDigit()).foregroundStyle(TVColor.primary)
            Text(label).font(TVType.detail.weight(.medium)).foregroundStyle(TVColor.tertiary)
        }
        .lineLimit(1)
        .minimumScaleFactor(0.7)
    }

    private func bar(_ share: Double, low: Bool) -> some View {
        Capsule().fill(Color.white.opacity(0.16))
            .overlay {
                GeometryReader { geo in
                    Capsule().fill(low ? TVColor.low : Color.white.opacity(0.88))
                        .frame(width: share > 0 ? max(8, geo.size.width * share) : 0)
                }
            }
            .frame(height: 8)
            .accessibilityHidden(true)
    }
}

// MARK: Rows

/// The rows of one group, under its name, with what they come to at the end of that line.
private struct PlaytimeGroup<Rows: View>: View {
    let title: String
    var aside: String?
    /// How far down the list its first row is.
    let order: Int
    @ViewBuilder let rows: () -> Rows

    var body: some View {
        VStack(alignment: .leading, spacing: 18) {
            HStack(alignment: .firstTextBaseline) {
                Text(title)
                Spacer(minLength: 20)
                if let aside { Text(aside).monospacedDigit() }
            }
            .font(TVType.caption.weight(.semibold))
            .foregroundStyle(TVColor.tertiary)
            .modifier(Arriving(order: order))
            VStack(alignment: .leading, spacing: 0) { rows() }
                .font(TVType.body)
                .background {
                    ArrivingSurface()
                        .padding(.horizontal, -SettingsMetrics.platterOutset - SettingsMetrics.groupInset)
                        .padding(.vertical, -SettingsMetrics.groupInset)
                }
        }
    }
}

private struct DaysList: View {
    let days: [Playtime.Day]
    @Binding var expanded: String?
    let reached: (Int) -> Void
    @EnvironmentObject private var app: AppModel
    @Environment(\.openGamePage) private var openGame
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        // How far down the list each day begins.
        let starts = days.reduce(into: [0]) { $0.append(($0.last ?? 0) + $1.games.count) }
        VStack(alignment: .leading, spacing: SettingsMetrics.groupGap) {
            ForEach(Array(days.enumerated()), id: \.element.id) { at, day in
                PlaytimeGroup(title: PlaytimeFormat.day(day.date), aside: PlaytimeFormat.duration(day.seconds), order: starts[at]) {
                    ForEach(Array(day.games.enumerated()), id: \.element.id) { i, game in
                        row(game, starts[at] + i)
                    }
                }
            }
        }
    }

    @ViewBuilder private func row(_ game: Playtime.DayGame, _ at: Int) -> some View {
        let several = game.sessions.count > 1, open = several && expanded == game.id
        let known = app.game(titled: game.title)
        let when = PlaytimeFormat.hours(from: game.sessions.first?.startDate, to: game.sessions.last?.endDate)
        VStack(alignment: .leading, spacing: 0) {
            Button {
                if several {
                    withAnimation(reduced ? nil : .spring(response: 0.36, dampingFraction: 1)) { expanded = open ? nil : game.id }
                } else if let known {
                    openGame?(known)
                }
            } label: {
                PlaytimeRow(title: game.title, seconds: game.seconds,
                            says: several ? "\(PlaytimeFormat.sessions(game.sessions.count)), \(when)" : when,
                            mark: several ? "chevron.down" : known == nil ? nil : "chevron.forward", turned: open)
                    .modifier(Reached(row: at, tell: reached))
            }
            .accessibilityIdentifier("playtime-row-\(at)")
            if several {
                // On the group's own surface and not in the row, so that the platter under focus
                // keeps its size while this comes out below it.
                Drawer(open: open) {
                    SessionTimes(sessions: game.sessions)
                    if let known {
                        Button { openGame?(known) } label: { SettingsRow(title: "Open \(known.title)", chevron: true).padding(.leading, Thumb.width + 22) }
                            .accessibilityIdentifier("playtime-open-\(at)")
                    }
                }
            }
        }
        .modifier(Arriving(order: at))
    }
}

/// When each of a day's sessions was, three to a line.
private struct SessionTimes: View {
    let sessions: [PlayedSession]

    var body: some View {
        Grid(alignment: .leading, horizontalSpacing: 56, verticalSpacing: 10) {
            ForEach(Array(stride(from: 0, to: sessions.count, by: 3)), id: \.self) { i in
                GridRow {
                    ForEach(sessions[i..<min(i + 3, sessions.count)]) { s in
                        HStack(spacing: 14) {
                            Text(PlaytimeFormat.hours(from: s.startDate, to: s.endDate)).fontWeight(.semibold).foregroundStyle(TVColor.primary)
                            Text(PlaytimeFormat.duration(s.seconds)).foregroundStyle(TVColor.tertiary)
                        }
                    }
                }
            }
        }
        .font(TVType.detail.monospacedDigit())
        .lineLimit(1)
        .padding(.leading, Thumb.width + 22)
        .padding(.top, 8)
        .padding(.bottom, 20)
    }
}

private struct GamesList: View {
    let totals: [Playtime.GameTotal]
    let most: Int
    let reached: (Int) -> Void
    @EnvironmentObject private var app: AppModel
    @Environment(\.openGamePage) private var openGame

    var body: some View {
        PlaytimeGroup(title: "Most Played", order: 0) {
            ForEach(Array(totals.enumerated()), id: \.element.key) { i, t in
                let known = app.game(titled: t.title)
                Button { if let known { openGame?(known) } } label: {
                    PlaytimeRow(title: t.title, seconds: t.seconds, says: PlaytimeFormat.sessions(t.count),
                                share: CGFloat(t.seconds) / CGFloat(most), mark: known == nil ? nil : "chevron.forward")
                        .modifier(Reached(row: i, tell: reached))
                }
                .accessibilityIdentifier("playtime-row-\(i)")
                .modifier(Arriving(order: i))
            }
        }
    }
}

/// A game: its picture, what there is to say about it, and how long it was played.
private struct PlaytimeRow: View {
    let title: String
    let seconds: Int
    let says: String
    /// Of the most played one's time, as a bar.
    var share: CGFloat?
    let mark: String?
    var turned = false

    var body: some View {
        HStack(spacing: 22) {
            Thumb(title: title)
            VStack(alignment: .leading, spacing: share == nil ? 4 : 8) {
                Text(title).lineLimit(1)
                HStack(spacing: 18) {
                    if let share {
                        ShareBar(share: share)
                    }
                    Text(says)
                        .font(TVType.detail)
                        .foregroundStyle(.rowSecondary)
                        .lineLimit(1)
                }
            }
            Spacer(minLength: 20)
            Text(PlaytimeFormat.duration(seconds)).fontWeight(.semibold).monospacedDigit().lineLimit(1).fixedSize()
            Image(systemName: mark ?? "chevron.forward")
                .font(TVType.detail.weight(.semibold))
                .foregroundStyle(.tertiary)
                .rotationEffect(.degrees(turned ? 180 : 0))
                .opacity(mark == nil ? 0 : 1)
                .frame(width: 26)
                .accessibilityHidden(true)
        }
        .padding(.vertical, 4)
    }
}

/// A game's part of the most played one's time. It fills as its list comes in, inside its own track.
private struct ShareBar: View {
    let share: CGFloat
    @Environment(\.playtimeArrives) private var arrives
    @Environment(\.tvReduceMotion) private var reduced
    @State private var filled = false

    var body: some View {
        Capsule().fill(Color.primary.opacity(0.14))
            .overlay(alignment: .leading) {
                Capsule().fill(Color.primary.opacity(0.7)).frame(width: filled || !arrives || reduced ? max(8, 420 * min(1, share)) : 8)
            }
            .frame(width: 420, height: 6)
            .onAppear { withAnimation(.spring(duration: 0.7, bounce: 0).delay(0.12)) { filled = true } }
    }
}

/// A game's picture, small: enough to tell what it is.
private struct Thumb: View {
    static let width: CGFloat = 128
    let title: String
    @EnvironmentObject private var app: AppModel

    var body: some View {
        TVArtwork(source: app.game(titled: title)?.tvThumb ?? .missing, title: "", titleOnPlaceholder: false, fill: true, placeholder: true)
            .frame(width: Self.width, height: 72)
            .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
            .accessibilityHidden(true)
    }
}

// MARK: Opening a game from anywhere

private struct OpenGamePageKey: EnvironmentKey {
    static let defaultValue: ((Game) -> Void)? = nil
}

extension EnvironmentValues {
    /// Opens a game's page over the current screen, from places that have no tile for it.
    var openGamePage: ((Game) -> Void)? {
        get { self[OpenGamePageKey.self] }
        set { self[OpenGamePageKey.self] = newValue }
    }
}
