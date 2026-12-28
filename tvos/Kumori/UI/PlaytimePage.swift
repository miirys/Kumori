import SwiftUI

/// Settings › Playtime: what has been played on GeForce NOW, on every device. The month at a
/// glance on top, then day by day, or the games by hours, a page at a time.
struct PlaytimePage: View {
    @EnvironmentObject private var app: AppModel
    @Environment(\.tvReduceMotion) private var reduced
    @State private var byGame = false
    @State private var dayPage = 0
    @State private var gamePage = 0
    @State private var expanded: String?
    /// Which way the list turns: 1 on, -1 back.
    @State private var way: CGFloat = 1
    /// The pager's arrows: -1 back, 1 on.
    @FocusState private var arrow: Int?
    @Namespace private var glide

    private static let perPage = 6

    var body: some View {
        // Worked out once for the whole page: every part of it reads the same sessions.
        let mine = local
        let sessions = app.playSessions.isEmpty ? mine : app.playSessions
        let totals = app.playSessions.isEmpty ? Playtime.byGame(mine) : app.gameTotals
        let days = Playtime.pages(of: Playtime.byDay(sessions), rows: Self.perPage)
        let pages = max(1, byGame ? (totals.count + Self.perPage - 1) / Self.perPage : days.count)
        let page = min(byGame ? gamePage : dayPage, pages - 1)
        SettingsPage(symbol: "clock", title: "Playtime") {
            Section {
                PlaytimeSummary(figures: figures(sessions), top: Array(totals.prefix(3)))
            }
            if totals.isEmpty {
                Section {
                    Text(app.playHistoryChecked ? "No playtime yet" : "Loading your play history\u{2026}")
                        .foregroundStyle(TVColor.secondary)
                        .frame(minHeight: SettingsMetrics.rowHeight)
                }
            } else {
                Section { tabs }.settingsBare()
                Section {
                    // The next page of the list takes the place of the last one, and what is
                    // below makes room.
                    ZStack(alignment: .topLeading) {
                        list(days: days, totals: totals, page: page)
                            .id(ListKey(byGame: byGame, page: page))
                            .transition(turning)
                    }
                    .frame(maxWidth: .infinity, alignment: .topLeading)
                }
                .settingsBare()
                if pages > 1 { Section { pager(page, of: pages) }.settingsBare() }
            }
        }
    }

    private struct ListKey: Hashable {
        let byGame: Bool
        let page: Int
    }

    @ViewBuilder private func list(days: [[Playtime.Day]], totals: [Playtime.GameTotal], page: Int) -> some View {
        if byGame {
            GamesList(totals: Array(totals.dropFirst(page * Self.perPage).prefix(Self.perPage)),
                      most: max(1, totals.first?.seconds ?? 1), here: app.playSessions.isEmpty)
        } else {
            DaysList(days: days.indices.contains(page) ? days[page] : [], expanded: $expanded)
        }
    }

    private var turning: AnyTransition {
        reduced ? .opacity : .asymmetric(
            insertion: .modifier(active: Carried(x: 96 * way), identity: Carried(x: 0)),
            removal: .modifier(active: Carried(x: -72 * way), identity: Carried(x: 0)).animation(.easeOut(duration: 0.22)))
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

    private func figures(_ sessions: [PlayedSession]) -> [PlaytimeSummary.Figure] {
        var out: [PlaytimeSummary.Figure] = []
        let m = app.membership
        if let total = m?.hoursTotal, let left = m?.hoursLeft, m?.unlimited != true {
            out.append(.init(value: PlaytimeFormat.duration(Int(max(0, total - left) * 3600)), label: "this month"))
        }
        let since = Date().addingTimeInterval(-30 * 86400)
        let used = sessions.filter { ($0.startDate ?? .distantPast) >= since }.reduce(0) { $0 + $1.seconds }
        out.append(.init(value: PlaytimeFormat.duration(used), label: app.playSessions.isEmpty ? "last 30 days on this Apple TV" : "last 30 days"))
        if m?.unlimited == true {
            out.append(.init(value: "Unlimited", label: "time left"))
        } else if let left = m?.hoursLeft {
            // "86 h", as "left" is in the words under it.
            out.append(.init(value: PlaytimeFormat.duration(Int(left * 3600)), label: "left this month"))
        }
        return out
    }

    // MARK: Turning

    private var tabs: some View {
        HStack(spacing: 6) {
            ForEach([false, true], id: \.self) { games in
                Button { turn(byGame: games) } label: { Text(games ? "By Game" : "By Day") }
                    .buttonStyle(PlaytimeTabStyle(chosen: byGame == games, glide: glide))
                    .accessibilityAddTraits(byGame == games ? .isSelected : [])
                    .settingsFocus(.item(.playtime, games ? 1 : 0))
                    .accessibilityIdentifier(games ? "playtime-by-game" : "playtime-by-day")
            }
        }
        .padding(6)
        .background { RoundedRectangle(cornerRadius: 28, style: .continuous).fill(Color.white.opacity(0.075)) }
        .fixedSize()
        .focusSection()
    }

    /// "2 of 8" between two arrows.
    private func pager(_ current: Int, of pages: Int) -> some View {
        HStack(spacing: 22) {
            // Not disabled at the ends: the press that reaches the last page would disable the
            // button under focus and throw focus out of the page. The arrow dims instead.
            Button { turn(to: current - 1, of: pages) } label: {
                Image(systemName: "chevron.left").opacity(current == 0 ? 0.3 : 1)
            }
                .buttonStyle(TVActionStyle(shape: .capsule, height: 64, alignment: .center))
                .fixedSize()
                .accessibilityLabel("Previous page")
                .focused($arrow, equals: -1)
                .accessibilityIdentifier("playtime-previous")
            Text("\(current + 1) of \(pages)")
                .font(TVType.callout.weight(.semibold).monospacedDigit())
                .foregroundStyle(TVColor.secondary)
                .contentTransition(reduced ? .opacity : .numericText())
                .frame(minWidth: 120)
            Button { turn(to: current + 1, of: pages) } label: {
                Image(systemName: "chevron.right").opacity(current >= pages - 1 ? 0.3 : 1)
            }
                .buttonStyle(TVActionStyle(shape: .capsule, height: 64, alignment: .center))
                .fixedSize()
                .accessibilityLabel("Next page")
                .focused($arrow, equals: 1)
                .accessibilityIdentifier("playtime-next")
        }
        .frame(maxWidth: .infinity)
        .focusSection()
        // Down from the list lands on the arrow that does something: on to the next page, or
        // back from the last one.
        .defaultFocus($arrow, current >= pages - 1 ? -1 : 1, priority: .userInitiated)
    }

    private var motion: Animation { reduced ? TVMotion.reducedFade : .spring(response: 0.42, dampingFraction: 1) }

    private func turn(to p: Int, of pages: Int) {
        guard (0..<pages).contains(p) else { return }
        turn(p > (byGame ? gamePage : dayPage) ? 1 : -1) { if byGame { gamePage = p } else { dayPage = p } }
    }

    private func turn(byGame games: Bool) {
        guard games != byGame else { return }
        turn(games ? 1 : -1) { byGame = games }
    }

    /// The way is set a moment ahead, so that the page leaving takes the right side too.
    private func turn(_ to: CGFloat, _ change: @escaping () -> Void) {
        way = to
        DispatchQueue.main.async {
            withAnimation(motion) {
                change()
                expanded = nil
            }
        }
    }
}

private struct Carried: ViewModifier {
    let x: CGFloat

    func body(content: Content) -> some View {
        content.opacity(x == 0 ? 1 : 0).blur(radius: x == 0 ? 0 : 9).offset(x: x)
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
                    ZStack {
                        if chosen { shape.fill(Color.white.opacity(0.14)).matchedGeometryEffect(id: "chosen", in: glide) }
                        shape.fill(TVColor.platter).opacity(focused ? 1 : 0)
                            .shadow(color: .black.opacity(lifted ? 0.5 : 0), radius: lifted ? 26 : 0, y: lifted ? 14 : 0)
                    }
                }
                .contentShape(shape)
                .scaleEffect(lifted ? (configuration.isPressed ? 1 : 1.05) : 1)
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

// MARK: Summary

/// The month at a glance, and the most played games.
private struct PlaytimeSummary: View {
    struct Figure: Identifiable {
        let value: String
        let label: String
        var id: String { label }
    }

    let figures: [Figure]
    let top: [Playtime.GameTotal]

    var body: some View {
        VStack(alignment: .leading, spacing: 30) {
            HStack(alignment: .firstTextBaseline, spacing: 64) {
                ForEach(figures) { f in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(f.value)
                            .font(.system(size: 52, weight: .bold).monospacedDigit())
                            .foregroundStyle(TVColor.primary)
                        Text(f.label)
                            .font(TVType.detail.weight(.medium))
                            .foregroundStyle(TVColor.tertiary)
                    }
                }
            }
            if !top.isEmpty {
                HStack(spacing: 28) {
                    ForEach(top, id: \.key) { g in
                        HStack(spacing: 16) {
                            Thumb(title: g.title)
                            VStack(alignment: .leading, spacing: 2) {
                                Text(g.title)
                                    .font(TVType.detail.weight(.semibold))
                                    .foregroundStyle(TVColor.primary)
                                    .lineLimit(1)
                                Text(PlaytimeFormat.duration(g.seconds))
                                    .font(TVType.detail.monospacedDigit())
                                    .foregroundStyle(TVColor.tertiary)
                            }
                        }
                        .frame(maxWidth: 360, alignment: .leading)
                    }
                }
            }
        }
        .padding(.vertical, 24)
        .frame(maxWidth: .infinity, alignment: .leading)
        .accessibilityElement(children: .combine)
    }
}

// MARK: Rows

/// The rows of one group, under its name, with what they come to at the end of that line.
private struct PlaytimeGroup<Rows: View>: View {
    let title: String
    var aside: String?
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
            VStack(alignment: .leading, spacing: 0) { rows() }
                .font(TVType.body)
                .background {
                    SettingsGroupSurface()
                        .padding(.horizontal, -SettingsMetrics.platterOutset - SettingsMetrics.groupInset)
                        .padding(.vertical, -SettingsMetrics.groupInset)
                }
        }
    }
}

private struct DaysList: View {
    let days: [Playtime.Day]
    @Binding var expanded: String?
    @EnvironmentObject private var app: AppModel
    @Environment(\.openGamePage) private var openGame
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        VStack(alignment: .leading, spacing: SettingsMetrics.groupGap) {
            ForEach(days) { day in
                PlaytimeGroup(title: PlaytimeFormat.day(day.date), aside: PlaytimeFormat.duration(day.seconds)) {
                    ForEach(day.games) { game in
                        let several = game.sessions.count > 1
                        let known = app.game(titled: game.title)
                        Button {
                            if several {
                                withAnimation(reduced ? TVMotion.reducedFade : .spring(response: 0.4, dampingFraction: 0.9)) {
                                    expanded = expanded == game.id ? nil : game.id
                                }
                            } else if let known {
                                openGame?(known)
                            }
                        } label: {
                            PlayedRow(game: game, open: several && expanded == game.id, mark: several ? "chevron.down" : known == nil ? nil : "chevron.forward")
                        }
                        if several, expanded == game.id, let known {
                            Button { openGame?(known) } label: { SettingsRow(title: "Open \(known.title)", chevron: true) }
                                .transition(reduced ? .opacity : .opacity.combined(with: .offset(x: 0, y: -24)))
                        }
                    }
                }
            }
        }
    }
}

private struct GamesList: View {
    let totals: [Playtime.GameTotal]
    let most: Int
    let here: Bool
    @EnvironmentObject private var app: AppModel
    @Environment(\.openGamePage) private var openGame

    var body: some View {
        PlaytimeGroup(title: here ? "On This Apple TV" : "All Time") {
            ForEach(totals, id: \.key) { t in
                let known = app.game(titled: t.title)
                Button { if let known { openGame?(known) } } label: {
                    PlaytimeRow(title: t.title, seconds: t.seconds, says: PlaytimeFormat.sessions(t.count),
                                share: CGFloat(t.seconds) / CGFloat(most), mark: known == nil ? nil : "chevron.forward")
                }
            }
        }
    }
}

/// A game on one day. With several sessions, each of them comes out under it.
private struct PlayedRow: View {
    let game: Playtime.DayGame
    let open: Bool
    let mark: String?
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        let when = PlaytimeFormat.hours(from: game.sessions.first?.startDate, to: game.sessions.last?.endDate)
        VStack(alignment: .leading, spacing: 18) {
            PlaytimeRow(title: game.title, seconds: game.seconds,
                        says: game.sessions.count > 1 ? "\(PlaytimeFormat.sessions(game.sessions.count)), \(when)" : when,
                        mark: mark, turned: open)
            if open {
                Grid(alignment: .leading, horizontalSpacing: 56, verticalSpacing: 8) {
                    ForEach(Array(stride(from: 0, to: game.sessions.count, by: 3)), id: \.self) { i in
                        GridRow {
                            ForEach(game.sessions[i..<min(i + 3, game.sessions.count)]) { s in
                                HStack(spacing: 14) {
                                    Text(PlaytimeFormat.hours(from: s.startDate, to: s.endDate)).fontWeight(.semibold)
                                    Text(PlaytimeFormat.duration(s.seconds)).foregroundStyle(.rowSecondary)
                                }
                            }
                        }
                    }
                }
                .font(TVType.detail.monospacedDigit())
                .padding(.leading, Thumb.width + 22)
                .padding(.bottom, 6)
                .transition(reduced ? .opacity : .opacity.combined(with: .offset(x: 0, y: -16)))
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
                        Capsule().fill(Color.primary.opacity(0.14))
                            .overlay(alignment: .leading) { Capsule().fill(Color.primary.opacity(0.7)).frame(width: max(8, 420 * share)) }
                            .frame(width: 420, height: 6)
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
