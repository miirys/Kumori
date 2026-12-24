import SwiftUI

// The browsing screens: Home, Library, Search and a game's detail screen (U02–U06).
// Everything here is built from the design system in UI/Design. See tvos/DESIGN-SYSTEM.md.

extension Game {
    /// Landscape art for shelves.
    var tvArt: TVArtworkSource { TVArtworkSource(banner ?? hero) }
    /// Portrait art for the library grid.
    var tvPoster: TVArtworkSource { TVArtworkSource(boxArt ?? banner) }
    /// The widest picture, for full-screen backdrops: 3840 wide, pixel for pixel what an
    /// Apple TV 4K draws a page at. (2560 was upscaled half again and looked soft on a 4K TV.)
    var tvHero: TVArtworkSource { TVArtworkSource(hero ?? banner) }
    /// The same picture at a card's size: a ninth of the pixels to fetch, decode and keep, so
    /// a shelf of opening cards and the blurred background never wait on 4K art.
    var tvHeroCard: TVArtworkSource {
        TVArtworkSource((hero ?? banner).map { $0.replacingOccurrences(of: "w=3840", with: "w=1280") })
    }

    /// "Action, Adventure"
    var metadataLine: String {
        genres.prefix(2).map(Self.genreLabel).joined(separator: ", ")
    }

    /// The catalogue sends some genres as "ROLE_PLAYING". Show them as "Role Playing".
    static func genreLabel(_ raw: String) -> String {
        let spaced = raw.replacingOccurrences(of: "_", with: " ")
        return spaced == spaced.uppercased() ? spaced.capitalized : spaced
    }
}

// MARK: Cards

/// A game as an expanding card: poster at rest, wide with its title and summary under focus.
/// Home, Library and Search all use it, so a game looks and moves the same everywhere.
struct GameCard: View {
    let game: Game
    let width: CGFloat
    /// Where its page grows from.
    let source: String
    let focus: FocusState<String?>.Binding
    let open: (Game, String) -> Void
    @EnvironmentObject private var app: AppModel

    var body: some View {
        TVExpandingCard(id: game.id, title: game.title, line: game.metadataLine, summary: game.summary,
                        // The clean backdrop, not the banner: the card sets the title itself.
                        poster: game.tvPoster, wide: game.tvHeroCard, width: width,
                        running: app.session(for: game) != nil, backdrop: game.tvHeroCard,
                        rowFocus: focus) { open(game, source) }
            .tvZoomSource(source, art: game.tvHeroCard, lift: 1.04, anchor: .leading)
            .modifier(StagePush(source: source))
    }
}

/// Games cut into rows of cards, for Library and Search. Each row scrolls sideways on its
/// own as a card opens, the way a Home shelf does.
struct GameRows: View {
    let games: [Game]
    /// Names the zoom sources: "library", "search".
    let place: String
    let open: (Game, String) -> Void
    @Environment(\.tvLayout) private var layout
    @Environment(\.dynamicTypeSize) private var typeSize

    private struct Row: Identifiable {
        let id: Int
        let games: [Game]
    }

    var body: some View {
        let perRow = typeSize.isAccessibilitySize ? 4 : (typeSize > .large ? 5 : 7)
        let rows = stride(from: 0, to: games.count, by: perRow).map {
            Row(id: $0, games: Array(games[$0..<min($0 + perRow, games.count)]))
        }
        LazyVStack(alignment: .leading, spacing: 0) {
            ForEach(rows) { row in
                TVExpandingShelf(title: nil, items: row.games) { g, w, focus in
                    GameCard(game: g, width: w, source: "\(place)|\(g.id)", focus: focus, open: open)
                }
            }
        }
    }
}

// MARK: Home

struct HomeView: View {
    /// Opens a game's page, zooming out of the view marked with the given source ID.
    let open: (Game, String) -> Void
    /// Goes to Search, from the empty state.
    let browse: () -> Void

    @EnvironmentObject private var app: AppModel
    @EnvironmentObject private var player: Player
    @State private var ending: ActiveSession?
    /// The End Game question is up. Kept apart from `ending`: the dialog closes before it
    /// reports End, and clearing the session with it left End with nothing to end.
    @State private var confirmingEnd = false
    /// Home opens on Play (or Resume), never on End Game or a tile halfway down the page.
    @FocusState private var heroFocus: HeroButton?
    @Environment(\.tvAmbient) private var ambient

    private enum HeroButton: Hashable { case play, details, end }

    var body: some View {
        TVPage {
            if hasContent {
                content
            } else if let problem = app.problem {
                TVStatusView(kind: .error, title: "Couldn\u{2019}t reach GeForce NOW",
                             message: problem) {
                    Button { Task { await app.load() } } label: { Label("Try Again", systemImage: "arrow.clockwise") }
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else if app.loaded {
                TVStatusView(kind: .empty, title: "Nothing to play yet") {
                    Button(action: browse) { Label("Search Games", systemImage: "magnifyingglass") }
                    Button { Task { await app.load() } } label: { Label("Reload", systemImage: "arrow.clockwise") }
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                TVStatusView(kind: .loading, title: "Loading your games")
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .endSessionConfirmation(
            isPresented: $confirmingEnd,
            title: ending.flatMap { app.game(for: $0)?.title } ?? "this game",
            onCancel: { ending = nil },
            onEnd: {
                if let s = ending { player.quit(s) }
                ending = nil
            }
        )
    }

    private var hasContent: Bool { !app.library.isEmpty || !app.shelves.isEmpty || !app.sessions.isEmpty }

    /// What the top of Home is about: a game running in the cloud first, then her featured
    /// game (`AppModel.featuredGame`).
    private var hero: (game: Game?, session: ActiveSession?)? {
        if let s = app.sessions.first { return (app.game(for: s), s) }
        if let g = app.featuredGame { return (g, nil) }
        return nil
    }

    private var content: some View {
        let top = hero
        let heroID = top?.game?.id
        let recent = app.recent.filter { $0.id != heroID }
        let running = app.sessions.dropFirst().compactMap { app.game(for: $0) }
        return ScrollView(.vertical) {
            VStack(alignment: .leading, spacing: TVTokens.section) {
                if let top {
                    heroSection(game: top.game, session: top.session)
                }
                if let problem = app.problem {
                    // Content is already on screen: say what went wrong without taking it away.
                    HStack(spacing: TVTokens.group) {
                        Text(problem)
                            .font(TVType.callout)
                            .foregroundStyle(TVColor.secondary)
                            .lineLimit(2)
                        Spacer(minLength: TVTokens.group)
                        Button { Task { await app.load() } } label: { Label("Try Again", systemImage: "arrow.clockwise") }
                            .modifier(GlassButton(compact: true))
                    }
                    .padding(.horizontal, TVTokens.group)
                    .padding(.vertical, TVTokens.medium)
                    .tvSurface(.grouped)
                    .padding(.horizontal, TVTokens.safeX)
                    .focusSection()
                }
                if !running.isEmpty {
                    shelf("Also running", running)
                }
                if !recent.isEmpty {
                    shelf("Recently played", Array(recent.prefix(12)))
                }
                // By position: two shelves can share an ID or a title, and the same game on
                // both then gave two cards one zoom source, so a page could grow out of the
                // wrong card.
                ForEach(Array(app.shelves.enumerated()), id: \.offset) { i, s in
                    shelf(s.title.isEmpty ? "More to play" : s.title, s.games, key: "\(i)")
                }
            }
            .padding(.bottom, TVTokens.safeY)
        }
        .scrollClipDisabled()
        // The hero art runs up under the tab bar, as in Apple's own apps.
        .ignoresSafeArea(edges: .top)
    }

    /// The game at the top of Home, its art filling the screen behind it.
    private func heroSection(game: Game?, session: ActiveSession?) -> some View {
        ZStack(alignment: .bottomLeading) {
            // The banner's picture fills the whole screen from the top, the way a game's page
            // draws it, and runs on under the first shelf, where it has dissolved. So the page
            // Details opens is the very same picture in the very same place: it comes up and
            // goes back by fading its words and shade over it, with nothing to move or line up.
            // (Cropped to this section's 800 points, the page had to shrink into a different
            // crop on Back, and landed short of it and snapped.)
            HomeHeroArt(source: game?.tvHero ?? .missing, ambient: ambient, zoom: "hero|\(game?.id ?? "")")
                .frame(height: TVTokens.stage.height)
                .frame(height: 800, alignment: .top)
            TVHeroBlock(
                title: game?.title ?? "A game on another device",
                eyebrow: session != nil ? "Still running" : nil,
                metadata: game?.metadataLine
            ) {
                Button {
                    player.launch(game, session: session)
                } label: {
                    Label(session != nil ? "Resume" : "Play", systemImage: "play.fill")
                        .fontWeight(.semibold)
                        .frame(minWidth: 140)
                }
                .modifier(GlassButton(compact: true))
                .fixedSize()
                .focused($heroFocus, equals: .play)
                .accessibilityIdentifier("hero-play")
                if let game {
                    Button { open(game, "hero|\(game.id)") } label: {
                        Label("Details", systemImage: "info.circle")
                    }
                    .modifier(GlassButton(compact: true))
                    .fixedSize()
                    .focused($heroFocus, equals: .details)
                    .accessibilityIdentifier("hero-details")
                }
                if let session {
                    Button { ending = session; confirmingEnd = true } label: { Label("End Game", systemImage: "stop.fill") }
                        .modifier(GlassButton(compact: true))
                        .fixedSize()
                        .focused($heroFocus, equals: .end)
                        .accessibilityIdentifier("hero-end")
                }
            }
            .padding(.horizontal, TVTokens.safeX)
            .padding(.bottom, TVTokens.medium)
            // The band with the title and buttons is one focus section across the whole
            // width, and it starts below the tab bar. Down from any tab and Up from any tile,
            // however far right, land here, and always on Play or Resume, never on End Game.
            .frame(maxWidth: .infinity, alignment: .leading)
            .focusSection()
            .defaultFocus($heroFocus, .play, priority: .userInitiated)
        }
        .frame(height: 800, alignment: .bottomLeading)
        .onChange(of: heroFocus) { _, now in
            if now != nil, let game { ambient?.show(game.tvHero) }
        }
        // Keyed on the game, not only on first appear: when a session starts or ends the hero
        // becomes another game, and the background kept the old one, so the hero's art (shown
        // only while the background is its game) stayed hidden.
        .task(id: game?.id) {
            if let game { ambient?.set(game.tvHero) }
        }
    }

    private func shelf(_ title: String, _ games: [Game], key: String = "") -> some View {
        TVExpandingShelf(title: title, items: games) { g, w, focus in
            GameCard(game: g, width: w, source: "\(title)\(key)|\(g.id)", focus: focus, open: open)
        }
    }
}

/// The hero's art, sharp at the top of Home. While focus is on another game further down,
/// the background shows that game and this art steps back, so the two never compete; it
/// returns when the background is this game again.
private struct HomeHeroArt: View {
    let source: TVArtworkSource
    let ambient: TVAmbient?
    /// The zoom source name Details opens the game's page from.
    let zoom: String

    var body: some View {
        if let ambient {
            Tracking(source: source, ambient: ambient, zoom: zoom)
        } else {
            TVBackdrop(source: source)
                .tvZoomSource(zoom, art: source, radius: 0)
        }
    }

    private struct Tracking: View {
        let source: TVArtworkSource
        @ObservedObject var ambient: TVAmbient
        let zoom: String
        @Environment(\.tvReduceMotion) private var reduced
        /// The banner's last picture, while the background still shows it: the banner has just
        /// become another game, and its art changes in place instead of leaving and returning.
        @State private var last: TVArtworkSource?

        var body: some View {
            let mine = ambient.source == source || ambient.source == .missing || ambient.source == last
            TVBackdrop(source: source)
                .tvZoomSource(zoom, art: source, radius: 0)
                .opacity(mine ? 1 : 0)
                .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.9), value: mine)
                .onChange(of: source) { old, _ in last = old }
                .onChange(of: ambient.source) { _, now in if now != last { last = nil } }
        }
    }
}

// MARK: Library

struct LibraryView: View {
    /// Opens a game's page, zooming out of the view marked with the given source ID.
    let open: (Game, String) -> Void
    let browse: () -> Void
    @EnvironmentObject private var app: AppModel

    var body: some View {
        TVPage {
            if app.library.isEmpty {
                Group {
                    // A failed reload says so, as Home does, rather than calling the library empty.
                    if let problem = app.problem {
                        TVStatusView(kind: .error, title: "Couldn\u{2019}t load your library", message: problem) {
                            Button { Task { await app.load() } } label: { Label("Try Again", systemImage: "arrow.clockwise") }
                        }
                    } else if app.loaded {
                        TVStatusView(kind: .empty, title: "Your library is empty",
                                     message: "Link your stores in GeForce NOW.") {
                            Button(action: browse) { Label("Search Games", systemImage: "magnifyingglass") }
                            Button { Task { await app.load() } } label: { Label("Reload", systemImage: "arrow.clockwise") }
                        }
                    } else {
                        TVStatusView(kind: .loading, title: "Loading your library")
                    }
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                ScrollView(.vertical) {
                    VStack(alignment: .leading, spacing: TVTokens.group) {
                        HStack(alignment: .firstTextBaseline, spacing: TVTokens.medium) {
                            Text("Library").font(TVType.section).foregroundStyle(TVColor.primary)
                                .accessibilityAddTraits(.isHeader)
                            Text("\(app.library.count) games").font(TVType.callout).foregroundStyle(TVColor.tertiary)
                        }
                        .padding(.horizontal, TVTokens.safeX)
                        GameRows(games: sorted, place: "library", open: open)
                    }
                    .padding(.top, TVTokens.group)
                    .padding(.bottom, TVTokens.safeY)
                }
                .scrollClipDisabled()
            }
        }
    }

    /// A to Z, so a game is where you expect it.
    private var sorted: [Game] { app.libraryAToZ }
}

// MARK: Search

struct SearchView: View {
    /// Opens a game's page, zooming out of the view marked with the given source ID.
    let open: (Game, String) -> Void
    @EnvironmentObject private var app: AppModel
    @State private var text: String
    @State private var results: [Game] = []
    /// What the results on screen were searched for, so "no results" only shows for an
    /// answer that really came back empty.
    @State private var answered: String?
    @State private var failed = false
    /// Goes up for Try Again, so the same text is asked again.
    @State private var attempt = 0

    init(open: @escaping (Game, String) -> Void, initialText: String = "") {
        self.open = open
        _text = State(initialValue: initialText)
    }

    private var query: String { text.trimmingCharacters(in: .whitespaces) }
    private var pending: Bool { query.count >= 2 && answered != query && !failed }

    var body: some View {
        // In its own navigation stack, as tvOS expects of a searchable tab: without one the
        // search field was drawn above the tab bar, and the other tabs kept the space it
        // took after leaving Search.
        NavigationStack {
            searchPage
        }
    }

    private var searchPage: some View {
        TVPage {
            ScrollView(.vertical) {
                VStack(alignment: .leading, spacing: TVTokens.group) {
                    if failed {
                        TVStatusView(kind: .error, title: "Couldn\u{2019}t reach GeForce NOW") {
                            Button { attempt += 1 } label: { Label("Try Again", systemImage: "arrow.clockwise") }
                        }
                        .frame(maxWidth: .infinity)
                    } else if query.count < 2 {
                        Text("Search by title")
                            .font(TVType.body)
                            .foregroundStyle(TVColor.tertiary)
                            .frame(maxWidth: .infinity)
                            .padding(.top, TVTokens.section)
                    } else if results.isEmpty && answered == query {
                        TVStatusView(kind: .empty, title: "No results for \u{201C}\(query)\u{201D}")
                            .frame(maxWidth: .infinity)
                    } else {
                        if !results.isEmpty {
                            TVSectionHeader(title: "Games")
                            GameRows(games: results, place: "search", open: open)
                        }
                        if pending && results.isEmpty {
                            ProgressView().frame(maxWidth: .infinity).padding(.top, TVTokens.section)
                        }
                    }
                }
                .padding(.vertical, TVTokens.group)
            }
            .scrollClipDisabled()
        }
        .searchable(text: $text, prompt: "Games")
        .task(id: "\(query)#\(attempt)") {
            failed = false
            let asked = query
            guard asked.count >= 2 else {
                results = []
                answered = nil
                return
            }
            // Wait for a pause in typing before asking.
            try? await Task.sleep(for: .milliseconds(350))
            if Task.isCancelled { return }
            let found = await app.search(asked)
            // A newer keystroke cancels this request; its answer must not replace anything.
            if Task.isCancelled || asked != query { return }
            if let found {
                results = found
                answered = asked
            } else {
                failed = true
            }
        }
    }
}

extension AppModel {
    /// The game at the top of Home when nothing is running: her own games only, never the
    /// catalogue's promotions. The one streamed the most on this Apple TV, then the last
    /// played, then the first in the library. The root's first background should use this
    /// too, so the two agree.
    var featuredGame: Game? {
        var seconds: [String: Int] = [:]
        for r in StreamHistory.shared.records {
            if let id = r.gameId { seconds[id, default: 0] += r.seconds }
        }
        if !seconds.isEmpty {
            func total(_ g: Game) -> Int { ([g.id] + g.variants.map(\.id)).reduce(0) { $0 + (seconds[$1] ?? 0) } }
            if let top = library.filter({ total($0) > 0 }).max(by: { total($0) < total($1) }) { return top }
        }
        return library.filter { $0.lastPlayed != nil }.max { ($0.lastPlayed ?? .distantPast) < ($1.lastPlayed ?? .distantPast) }
            ?? library.first
    }
}
