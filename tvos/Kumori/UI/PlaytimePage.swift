import SwiftUI

/// Settings › Playtime: what has been played on GeForce NOW, on every device, the way the
/// account's playtime page on nvidia.com lists it, in the app's own glass. A summary of the
/// month on top, then the sessions a page at a time, or the games by hours.
struct PlaytimePage: View {
    @EnvironmentObject private var app: AppModel
    @Environment(\.openGamePage) private var openGame
    @Environment(\.tvReduceMotion) private var reduced
    @State private var byGame = false
    @State private var page = 0
    @State private var gamesPage = 0
    @State private var expanded: String?
    /// The pager's arrows: -1 back, 1 on.
    @FocusState private var arrow: Int?

    private static let perPage = 6

    var body: some View {
        // Worked out once for the whole page: every part of it reads the same sessions.
        let mine = local
        let sessions = app.playSessions.isEmpty ? mine : app.playSessions
        let totals = app.playSessions.isEmpty ? Playtime.byGame(mine) : app.gameTotals
        SettingsPage(symbol: "clock", title: "Playtime") {
            Section {
                PlaytimeSummary(used: usedThisMonth(sessions), left: app.membership?.hoursLeft.map { Int($0 * 3600) },
                                unlimited: app.membership?.unlimited ?? false, top: topGames(totals),
                                localOnly: app.playSessions.isEmpty)
            }
            Section {
                HStack(spacing: 18) {
                    tab("Sessions", on: !byGame) { byGame = false }
                        .settingsFocus(.item(.playtime, 0))
                    tab("By Game", on: byGame) { byGame = true }
                }
                .focusSection()
            }
            if byGame {
                Section(app.playSessions.isEmpty ? "On This Apple TV" : "All Time") { gamesList(totals) }
            } else {
                Section(sessionsHeader(sessions)) { sessionsList(sessions) }
            }
        }
    }

    // MARK: Sessions

    /// The streams this Apple TV has played itself. They stand in for the account's history
    /// from NVIDIA (every device) until that has come, so the page is never empty after
    /// you've played.
    private var local: [PlayedSession] {
        guard app.playSessions.isEmpty else { return [] }
        return StreamHistory.shared.records.reversed().compactMap { r in
            let title = r.title ?? r.gameId.flatMap { id in app.library.first { $0.id == id }?.title }
            guard let title, r.seconds >= 60 else { return nil }
            return PlayedSession(title: title, start: ISODate.string(r.startedAt), seconds: r.seconds,
                                 startDate: r.startedAt, store: nil,
                                 resolution: r.height.map { $0 >= 2160 ? "4K" : "\($0)p" }, fps: r.targetFps,
                                 device: "This Apple TV", membership: nil)
        }
    }

    private static func pages(_ count: Int) -> Int { max(1, (count + perPage - 1) / perPage) }

    private func sessionsHeader(_ sessions: [PlayedSession]) -> String {
        if sessions.isEmpty { return "Sessions" }
        let count = sessions.count == 1 ? "1 session" : "\(sessions.count.formatted()) sessions"
        return app.playSessions.isEmpty ? "\(count) on this Apple TV" : count
    }

    @ViewBuilder private func sessionsList(_ sessions: [PlayedSession]) -> some View {
        if sessions.isEmpty {
            Text(app.playHistoryChecked ? "No sessions yet" : "Loading your play history\u{2026}")
                .font(TVType.callout)
                .foregroundStyle(TVColor.secondary)
                .frame(minHeight: SettingsMetrics.rowHeight)
        } else {
            let pages = Self.pages(sessions.count)
            let current = min(page, pages - 1)
            let slice = Array(sessions.dropFirst(current * Self.perPage).prefix(Self.perPage))
            ForEach(slice) { s in
                Button {
                    withAnimation(motion) {
                        expanded = expanded == s.id ? nil : s.id
                    }
                } label: {
                    SessionRow(session: s, art: art(for: s.title), open: expanded == s.id)
                }
                if expanded == s.id, let g = app.game(titled: s.title), let openGame {
                    Button { openGame(g) } label: {
                        SettingsRow(title: "Open \(g.title)", icon: "arrow.up.forward.app", chevron: true)
                    }
                    .transition(Self.unfold(reduced))
                }
            }
            if pages > 1 { pager(current, of: pages, turning: $page) }
        }
    }

    /// "2 of 8" between two arrows, the way the playtime page on nvidia.com pages its sessions.
    private func pager(_ current: Int, of pages: Int, turning page: Binding<Int>) -> some View {
        HStack(spacing: 22) {
            // Not disabled at the ends: the press that reaches the last page would disable the
            // button under focus and throw focus out of the page. The arrow dims instead.
            Button { turn(page, to: current - 1, of: pages) } label: {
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
            Button { turn(page, to: current + 1, of: pages) } label: {
                Image(systemName: "chevron.right").opacity(current >= pages - 1 ? 0.3 : 1)
            }
                .buttonStyle(TVActionStyle(shape: .capsule, height: 64, alignment: .center))
                .fixedSize()
                .accessibilityLabel("Next page")
                .focused($arrow, equals: 1)
                .accessibilityIdentifier("playtime-next")
        }
        .frame(maxWidth: .infinity)
        .padding(.top, 18)
        .focusSection()
        // Down from the list lands on the arrow that does something: on to the next page, or
        // back from the last one.
        .defaultFocus($arrow, current >= pages - 1 ? -1 : 1, priority: .userInitiated)
    }

    private var motion: Animation { reduced ? TVMotion.reducedFade : .spring(response: 0.4, dampingFraction: 0.9) }

    /// How a session's details come out from under its row.
    fileprivate static func unfold(_ reduced: Bool) -> AnyTransition {
        reduced ? .opacity : .opacity.combined(with: .move(edge: .top))
    }

    private func turn(_ page: Binding<Int>, to p: Int, of pages: Int) {
        guard (0..<pages).contains(p) else { return }
        withAnimation(motion) {
            page.wrappedValue = p
            expanded = nil
        }
    }

    // MARK: By game

    @ViewBuilder private func gamesList(_ totals: [Playtime.GameTotal]) -> some View {
        if totals.isEmpty {
            Text(app.playHistoryChecked ? "No games played yet" : "Loading your play history\u{2026}")
                .font(TVType.callout)
                .foregroundStyle(TVColor.secondary)
                .frame(minHeight: SettingsMetrics.rowHeight)
        } else {
            let most = max(1, totals.first?.seconds ?? 1)
            // A page at a time, like the sessions: every row is its own piece of glass, and a
            // long history put a hundred of them in the page at once.
            let pages = Self.pages(totals.count)
            let current = min(gamesPage, pages - 1)
            ForEach(totals.dropFirst(current * Self.perPage).prefix(Self.perPage), id: \.key) { t in
                Button {
                    if let g = app.game(titled: t.title), let openGame { openGame(g) }
                } label: {
                    GameTotalRow(title: t.title, seconds: t.seconds, sessions: t.count,
                                 share: CGFloat(t.seconds) / CGFloat(most), art: art(for: t.title))
                }
            }
            if pages > 1 { pager(current, of: pages, turning: $gamesPage) }
        }
    }

    // MARK: Parts

    private func tab(_ title: String, on: Bool, _ action: @escaping () -> Void) -> some View {
        Button {
            withAnimation(motion) {
                action()
                expanded = nil
            }
        } label: { Text(title) }
            .buttonStyle(TVActionStyle(shape: .capsule, selected: on, height: 64, alignment: .center))
            .fixedSize()
    }

    /// Time played in the last 30 days, the length of a playtime month.
    private func usedThisMonth(_ sessions: [PlayedSession]) -> Int {
        let since = Date().addingTimeInterval(-30 * 86400)
        return sessions.filter { ($0.startDate ?? .distantPast) >= since }.reduce(0) { $0 + $1.seconds }
    }

    private func topGames(_ totals: [Playtime.GameTotal]) -> [(title: String, seconds: Int, art: TVArtworkSource)] {
        totals.prefix(3).map { (title: $0.title, seconds: $0.seconds, art: art(for: $0.title)) }
    }

    private func art(for title: String) -> TVArtworkSource {
        app.game(titled: title)?.tvThumb ?? .missing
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
}

// MARK: Summary

/// The month at a glance: time used against time left as one bar, and the most played games.
private struct PlaytimeSummary: View {
    let used: Int
    let left: Int?
    let unlimited: Bool
    let top: [(title: String, seconds: Int, art: TVArtworkSource)]
    /// Only this Apple TV's own streams are known, not the account's history.
    var localOnly = false

    var body: some View {
        VStack(alignment: .leading, spacing: 26) {
            HStack(alignment: .firstTextBaseline, spacing: 40) {
                figure(PlaytimeFormat.duration(used), localOnly ? "played on this Apple TV in the last 30 days" : "played in the last 30 days")
                if unlimited {
                    figure("Unlimited", "time left")
                } else if let left {
                    figure(PlaytimeFormat.left(hours: Double(left) / 3600), "left this month")
                }
                Spacer(minLength: 0)
            }
            if !unlimited, let left {
                UsageBar(fraction: used + left > 0 ? CGFloat(used) / CGFloat(used + left) : 0)
            }
            if !top.isEmpty {
                HStack(spacing: 28) {
                    ForEach(Array(top.enumerated()), id: \.offset) { _, g in
                        HStack(spacing: 14) {
                            TVArtwork(source: g.art, title: "", titleOnPlaceholder: false, fill: true, placeholder: true)
                                .frame(width: 72, height: 40)
                                .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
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
                        .frame(maxWidth: 320, alignment: .leading)
                    }
                }
            }
        }
        .padding(34)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background {
            let shape = RoundedRectangle(cornerRadius: 30, style: .continuous)
            SettingsRowGlass(shape: shape)
        }
        // As wide as the rows under it.
        .padding(.horizontal, -SettingsMetrics.platterOutset)
        .accessibilityElement(children: .combine)
    }

    private func figure(_ value: String, _ label: String) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(value)
                .font(.system(size: 52, weight: .bold).monospacedDigit())
                .foregroundStyle(TVColor.primary)
            Text(label)
                .font(TVType.detail.weight(.medium))
                .foregroundStyle(TVColor.tertiary)
        }
    }
}

/// Time used, as a bar whose length is the real share of the month. It fills once, as the
/// page opens, and then stays still.
private struct UsageBar: View {
    let fraction: CGFloat
    @Environment(\.tvReduceMotion) private var reduced
    @State private var grown = false

    var body: some View {
        GeometryReader { geo in
            let w = geo.size.width
            let fill = max(16, w * min(1, max(0, fraction)) * (grown ? 1 : 0.0001))
            ZStack(alignment: .leading) {
                Capsule().fill(Color.white.opacity(0.1))
                Capsule()
                    .fill(Color(white: 0.92))
                    .frame(width: fill)
                    // Nothing used, nothing drawn: the shortest bar still reads as some.
                    .opacity(fraction > 0 ? 1 : 0)
            }
        }
        .frame(height: 16)
        .onAppear {
            withAnimation(reduced ? nil : .spring(response: 0.9, dampingFraction: 0.85).delay(0.15)) { grown = true }
        }
        .accessibilityLabel("\(Int((fraction * 100).rounded())) percent of this month\u{2019}s time used")
    }
}

// MARK: Rows

private struct SessionRow: View {
    let session: PlayedSession
    let art: TVArtworkSource
    let open: Bool
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 22) {
                Thumb(art: art)
                VStack(alignment: .leading, spacing: 4) {
                    Text(session.title).lineLimit(1)
                    Text(dateLine)
                        .font(TVType.detail)
                        .foregroundStyle(.rowSecondary)
                }
                Spacer(minLength: 20)
                Text(PlaytimeFormat.duration(session.seconds))
                    .monospacedDigit()
                    .foregroundStyle(.rowSecondary)
                Image(systemName: "chevron.down")
                    .font(TVType.detail.weight(.semibold))
                    .foregroundStyle(.tertiary)
                    .rotationEffect(.degrees(open ? 180 : 0))
            }
            if open {
                HStack(alignment: .top, spacing: 36) {
                    ForEach(details, id: \.0) { d in
                        VStack(alignment: .leading, spacing: 4) {
                            Text(d.0)
                                .font(TVType.detail.weight(.semibold))
                                .foregroundStyle(.rowSecondary)
                            Text(d.1)
                                .font(TVType.callout.weight(.semibold))
                                .lineLimit(1)
                                .minimumScaleFactor(0.75)
                        }
                    }
                }
                .padding(.leading, 118)
                .transition(PlaytimePage.unfold(reduced))
            }
        }
    }

    private var dateLine: String {
        guard let d = session.startDate else { return session.start }
        let style = Date.FormatStyle.dateTime.weekday(.abbreviated).day().month(.abbreviated).hour().minute()
        // The history goes back years: a date from another year says which.
        let thisYear = Calendar.current.isDate(d, equalTo: Date(), toGranularity: .year)
        return d.formatted(thisYear ? style : style.year())
    }

    private var details: [(String, String)] {
        var out: [(String, String)] = []
        if let s = session.startDate, let e = session.endDate, s < e {
            out.append(("Time", (s..<e).formatted(date: .omitted, time: .shortened)))
        }
        if let store = session.store { out.append(("Store", Stores.label(store))) }
        let quality = [session.resolution, session.fps.map { "\($0) fps" }].compactMap { $0 }.joined(separator: ", ")
        if !quality.isEmpty { out.append(("Quality", quality)) }
        if let device = session.device { out.append(("Device", device)) }
        if let tier = session.membership { out.append(("Membership", tier.replacingOccurrences(of: "_", with: " ").capitalized)) }
        if out.isEmpty { out.append(("Length", PlaytimeFormat.duration(session.seconds))) }
        return out
    }
}

private struct GameTotalRow: View {
    let title: String
    let seconds: Int
    let sessions: Int
    let share: CGFloat
    let art: TVArtworkSource

    var body: some View {
        HStack(spacing: 22) {
            Thumb(art: art)
            VStack(alignment: .leading, spacing: 8) {
                HStack(alignment: .firstTextBaseline) {
                    Text(title).lineLimit(1)
                    Spacer(minLength: 20)
                    Text(PlaytimeFormat.duration(seconds)).monospacedDigit().foregroundStyle(.rowSecondary)
                }
                HStack(spacing: 16) {
                    GeometryReader { geo in
                        Capsule().fill(Color.primary.opacity(0.14))
                            .overlay(alignment: .leading) {
                                Capsule().fill(Color.primary.opacity(0.7)).frame(width: max(8, geo.size.width * share))
                            }
                    }
                    .frame(height: 6)
                    Text(sessions == 1 ? "1 session" : "\(sessions.formatted()) sessions")
                        .font(TVType.detail)
                        .foregroundStyle(.rowSecondary)
                        .fixedSize()
                }
            }
        }
    }
}

/// A game's picture, small: enough to tell what it is.
private struct Thumb: View {
    let art: TVArtworkSource

    var body: some View {
        TVArtwork(source: art, title: "", titleOnPlaceholder: false, fill: true, placeholder: true)
            .frame(width: 96, height: 54)
            .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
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

    /// What Back does while a game's page is over this screen, for the moments focus is still
    /// here and not on the page. Nil with no page up.
    var gamePageBack: (() -> Void)? {
        get { self[GamePageBackKey.self] }
        set { self[GamePageBackKey.self] = newValue }
    }
}

private struct GamePageBackKey: EnvironmentKey {
    static let defaultValue: (() -> Void)? = nil
}
