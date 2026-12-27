import SwiftUI

// The browsing screens: Home, Library, Search and a game's detail screen (U02–U06).
// Everything here is built from the design system in UI/Design. See tvos/DESIGN-SYSTEM.md.

extension Game {
    /// Landscape art for shelves.
    var tvArt: TVArtworkSource { TVArtworkSource(banner ?? hero) }
    /// Portrait art.
    var tvPoster: TVArtworkSource { TVArtworkSource(boxArt ?? banner) }
    /// The widest picture, for full-screen backdrops: 3840 wide, pixel for pixel what an
    /// Apple TV 4K draws a page at. (2560 was upscaled half again and looked soft on a 4K TV.)
    var tvHero: TVArtworkSource { TVArtworkSource(hero ?? banner) }
    /// The same picture at a tile's size: a ninth of the pixels to fetch, decode and keep, so
    /// a shelf of tiles and the blurred background never wait on 4K art.
    var tvHeroCard: TVArtworkSource {
        TVArtworkSource((hero ?? banner).map { $0.replacingOccurrences(of: "w=3840", with: "w=1280") })
    }

    /// And small enough for a thumbnail in a list, which is drawn a hundred points wide.
    var tvThumb: TVArtworkSource {
        TVArtworkSource((hero ?? banner).map {
            $0.replacingOccurrences(of: "w=3840", with: "w=320").replacingOccurrences(of: "w=1280", with: "w=320")
        })
    }

    var tvLogo: URL? { logo.flatMap { URL(string: $0) } }

    /// "Action, Adventure"
    var metadataLine: String {
        genres.prefix(2).joined(separator: ", ")
    }
}

// MARK: Tiles

/// A game as a tile: its art and logo at rest, up with a few words about it under focus.
/// Home, Library and Search all use it, so a game looks and moves the same everywhere.
struct GameTile: View {
    let game: Game
    let width: CGFloat
    /// Where its page grows from.
    let source: String
    let focus: FocusState<String?>.Binding
    let open: (Game, String) -> Void
    @EnvironmentObject private var app: AppModel

    var body: some View {
        TVGameTile(id: game.id, title: game.title, line: game.metadataLine, summary: game.summary,
                   art: game.tvHeroCard, logo: game.tvLogo, width: width,
                   running: app.session(for: game) != nil, rowFocus: focus) { open(game, source) }
            .tvZoomSource(source, art: game.tvHeroCard, lift: TVGameTile.lift, rise: TVGameTile.rise)
            .modifier(StagePush(source: source))
    }
}

/// Games cut into rows of tiles, for Library and Search.
struct GameRows: View {
    let games: [Game]
    /// Names the zoom sources: "library", "search".
    let place: String
    let open: (Game, String) -> Void
    @Environment(\.dynamicTypeSize) private var typeSize

    private struct Row: Identifiable {
        let id: Int
        let games: [Game]
    }

    var body: some View {
        let perRow = TVTokens.columns(.landscape, at: typeSize)
        let rows = stride(from: 0, to: games.count, by: perRow).map {
            Row(id: $0, games: Array(games[$0..<min($0 + perRow, games.count)]))
        }
        LazyVStack(alignment: .leading, spacing: 0) {
            ForEach(rows) { row in
                TVTileShelf(title: nil, items: row.games) { g, w, focus in
                    GameTile(game: g, width: w, source: "\(place)|\(g.id)", focus: focus, open: open)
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
    /// Home is the tab on screen.
    var active = true

    @EnvironmentObject private var app: AppModel
    @Environment(\.player) private var player
    @State private var ending: ActiveSession?
    /// The End Game question is up. Kept apart from `ending`: the dialog closes before it
    /// reports End, and clearing the session with it left End with nothing to end.
    @State private var confirmingEnd = false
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
                if let s = ending { player?.quit(s) }
                ending = nil
            }
        )
    }

    private var hasContent: Bool { !app.library.isEmpty || !app.shelves.isEmpty || !app.sessions.isEmpty }

    /// What the top of Home turns through: a game running in the cloud, or else the featured one
    /// (`AppModel.featuredGame`), and then the last ones played.
    private var banners: [HomeBanner] {
        var all: [HomeBanner] = []
        if let s = app.sessions.first {
            all.append(HomeBanner(game: app.game(for: s), session: s))
        } else if let g = app.featuredGame {
            all.append(HomeBanner(game: g, session: nil))
        }
        guard let first = all.first else { return [] }
        return all + app.recent.filter { $0.id != first.game?.id }.prefix(5).map { HomeBanner(game: $0, session: app.session(for: $0)) }
    }

    private var content: some View {
        let banners = banners
        // The game the banner opens on is not shown twice.
        let recent = app.recent.filter { $0.id != banners.first?.game?.id }
        let running = app.sessions.dropFirst().compactMap { app.game(for: $0) }
        return ScrollViewReader { proxy in
            ScrollView(.vertical) {
                VStack(alignment: .leading, spacing: TVTokens.section) {
                    if !banners.isEmpty {
                        HomeBannerView(banners: banners, active: active, open: open,
                                       end: { ending = $0; confirmingEnd = true },
                                       top: { withAnimation(TVMotion.panel) { proxy.scrollTo(Self.top, anchor: .top) } })
                            .id(Self.top)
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
                    // Made as they come near the screen. All at once, Home built and decoded
                    // a row of tiles for every shelf NVIDIA has before its first frame.
                    LazyVStack(alignment: .leading, spacing: TVTokens.section) {
                        if !running.isEmpty {
                            shelf("Also running", running)
                        }
                        if !recent.isEmpty {
                            shelf("Recently played", Array(recent.prefix(12)))
                        }
                        // By position: two shelves can share an ID or a title, and the same game
                        // on both then gave two tiles one zoom source, so a page could grow out
                        // of the wrong tile.
                        ForEach(Array(app.shelves.enumerated()), id: \.offset) { i, s in
                            shelf(s.title.isEmpty ? "More to play" : s.title, s.games, key: "\(i)")
                        }
                    }
                }
                .padding(.bottom, TVTokens.safeY)
            }
            .scrollClipDisabled()
            // The hero art runs up under the tab bar, as in Apple's own apps.
            .ignoresSafeArea(edges: .top)
        }
    }

    private static let top = "home-top"

    private func shelf(_ title: String, _ games: [Game], key: String = "") -> some View {
        TVTileShelf(title: title, items: games) { g, w, focus in
            GameTile(game: g, width: w, source: "\(title)\(key)|\(g.id)", focus: focus, open: open)
        }
    }
}

/// One of the games the top of Home turns through.
struct HomeBanner: Equatable, Identifiable {
    let game: Game?
    let session: ActiveSession?
    var id: String { game?.id ?? session?.id ?? "" }
}

/// The top of Home: one game, its art filling the screen behind it. Left from its first button and
/// Right from its last turn to the next one, and left alone it turns by itself, twice round at
/// most, so a TV left on Home comes to rest. With a game running it stays on that one, since
/// Resume is what the player came for.
private struct HomeBannerView: View {
    let banners: [HomeBanner]
    /// Home is the tab on screen.
    let active: Bool
    let open: (Game, String) -> Void
    let end: (ActiveSession) -> Void
    /// Scrolls Home back to its top.
    let top: () -> Void

    @Environment(\.player) private var player
    @Environment(\.tvAmbient) private var ambient
    @Environment(\.tvLayout) private var layout
    @Environment(\.dynamicTypeSize) private var typeSize
    @Environment(\.tvReduceMotion) private var reduced
    @Environment(\.scenePhase) private var scenePhase
    @Environment(\.tvZoomHeldSource) private var held
    /// Home opens on Play (or Resume), never on End Game or a tile halfway down the page.
    @FocusState private var focus: Control?
    @State private var turn = 0
    /// What the words say. They follow the picture a moment later, so the old name is never on
    /// the new art.
    @State private var said: HomeBanner?
    @State private var there = true
    @State private var drift: CGFloat = 0
    @State private var turnedAt = Date.distantPast
    /// Turned by itself this many times since anyone pressed anything.
    @State private var alone = 0
    @State private var scrolled = false
    @State private var visible = false
    /// A shelf's heading, which grows with the text size.
    @ScaledMetric(relativeTo: .headline) private var heading: CGFloat = 46

    private enum Control: Hashable { case play, details, end }

    private var banner: HomeBanner { banners[min(turn, banners.count - 1)] }
    /// Tall enough that the first shelf is whole under it.
    private var height: CGFloat {
        let tile = TVGameTile.height(for: layout.tileWidth(.landscape, at: typeSize))
        return max(600, TVTokens.stage.height - TVTokens.safeY - tile - TVTokens.group - heading - TVTokens.section)
    }

    private var turnsAlone: Bool {
        banners.count > 1 && active && visible && !scrolled && !reduced && held == nil && banners[0].session == nil
            && scenePhase == .active && alone < banners.count * 2
    }

    var body: some View {
        let banner = banner
        let game = banner.game
        let words = said ?? banner
        ZStack(alignment: .bottomLeading) {
            // The banner's picture fills the whole screen from the top, the way a game's page
            // draws it, and runs on under the first shelf, where it has dissolved. So the page
            // Details opens is the very same picture in the very same place: it comes up and
            // goes back by fading its words and shade over it, with nothing to move or line up.
            // (Cropped to this section's height, the page had to shrink into a different
            // crop on Back, and landed short of it and snapped.)
            HomeHeroArt(source: game?.tvHero ?? .missing, ambient: ambient, zoom: "hero|\(game?.id ?? "")")
                .frame(height: TVTokens.stage.height)
                .frame(height: height, alignment: .top)
            VStack(alignment: .leading, spacing: TVTokens.medium) {
                TVHeroWords(title: words.game?.title ?? "A game on another device",
                            eyebrow: words.session != nil ? "Still running" : nil,
                            metadata: words.game?.metadataLine)
                    .offset(x: reduced ? 0 : drift)
                    .opacity(there ? 1 : 0)
                buttons(banner)
            }
            .padding(.horizontal, TVTokens.safeX)
            .padding(.bottom, TVTokens.medium)
            // The band with the title and buttons is one focus section across the whole
            // width, and it starts below the tab bar. Down from any tab and Up from any tile,
            // however far right, land here, and always on Play or Resume, never on End Game.
            .frame(maxWidth: .infinity, alignment: .leading)
            .focusSection()
            .defaultFocus($focus, .play, priority: .userInitiated)
            if banners.count > 1 { dots }
        }
        .frame(height: height, alignment: .bottomLeading)
        .onGeometryChange(for: Bool.self) { $0.frame(in: .global).minY < -40 } action: { scrolled = $0 }
        .onAppear { visible = true }
        .onDisappear { visible = false; LinkNavigator.shared.focusedMove = nil }
        .onChange(of: focus) { _, now in
            listen()
            guard now != nil else { return }
            alone = 0
            if let game { ambient?.show(game.tvHero, banner: true) }
            if scrolled { top() }
        }
        // Keyed on the game, not only on first appear: when a session starts or ends the hero
        // becomes another game, and the background kept the old one, so the hero's art (shown
        // only while the background is its game) stayed hidden.
        .task(id: game?.id) {
            if let game { ambient?.set(game.tvHero) }
        }
        // The same game stays up when the library is read again, unless one has started.
        .onChange(of: banners.map(\.id)) { was, now in
            let old = was.indices.contains(turn) ? was[turn] : nil
            turn = banners[0].session != nil ? 0 : old.flatMap { now.firstIndex(of: $0) } ?? 0
            said = nil
            if focus == .end, self.banner.session == nil { focus = .play }
            listen()
        }
        .task(id: Round(on: turnsAlone, turn: turn)) {
            guard turnsAlone else { return }
            // The next picture is ready before it is asked for.
            if let next = banners[(turn + 1) % banners.count].game?.tvHero.remoteURL { TVImageCache.shared.prefetch([next]) }
            try? await Task.sleep(for: .seconds(9))
            guard !Task.isCancelled, turnsAlone, player?.active != true else { return }
            alone += 1
            go(1)
        }
    }

    private struct Round: Hashable {
        let on: Bool
        let turn: Int
    }

    private func buttons(_ banner: HomeBanner) -> some View {
        // One layout that changes shape, not two copies of the buttons: swapping between two
        // takes focus away from whichever button had it.
        let row = typeSize.isAccessibilitySize
            ? AnyLayout(VStackLayout(alignment: .leading, spacing: TVTokens.medium))
            : AnyLayout(HStackLayout(spacing: TVTokens.group))
        return row {
            Button {
                if sure { player?.launch(banner.game, session: banner.session) }
            } label: {
                Label(banner.session != nil ? "Resume" : "Play", systemImage: "play.fill")
                    .fontWeight(.semibold)
                    .frame(minWidth: 140)
            }
            .modifier(GlassButton(compact: true))
            .fixedSize()
            .focused($focus, equals: .play)
            .onMoveCommand { move($0, at: .play) }
            .accessibilityIdentifier("hero-play")
            if let game = banner.game {
                Button { if sure { open(game, "hero|\(game.id)") } } label: {
                    Label("Details", systemImage: "info.circle")
                }
                .modifier(GlassButton(compact: true))
                .fixedSize()
                .focused($focus, equals: .details)
                .onMoveCommand { move($0, at: .details) }
                .accessibilityIdentifier("hero-details")
            }
            if let session = banner.session {
                Button { if sure { end(session) } } label: { Label("End Game", systemImage: "stop.fill") }
                    .modifier(GlassButton(compact: true))
                    .fixedSize()
                    .focused($focus, equals: .end)
                    .onMoveCommand { move($0, at: .end) }
                    .accessibilityIdentifier("hero-end")
            }
        }
        .padding(.top, TVTokens.small)
    }

    /// Which of the games this is. Nothing to press: the buttons turn it.
    private var dots: some View {
        HStack(spacing: 14) {
            ForEach(banners.indices, id: \.self) { i in
                Capsule()
                    .fill(Color.white)
                    .frame(width: i == turn ? 32 : 11, height: 11)
                    .opacity(i == turn ? 0.96 : 0.36)
            }
        }
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.4, dampingFraction: 0.86), value: turn)
        .frame(maxWidth: .infinity, alignment: .center)
        .padding(.bottom, TVTokens.medium + 27)
        .allowsHitTesting(false)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("Game \(turn + 1) of \(banners.count)")
        .accessibilityIdentifier("hero-dots")
    }

    // MARK: Turning

    /// A press meant for the game that has just turned away does nothing.
    private var sure: Bool { Date().timeIntervalSince(turnedAt) > 0.5 }

    private func move(_ direction: MoveCommandDirection, at control: Control) {
        switch direction {
        case .left: _ = turned(.left, at: control)
        case .right: _ = turned(.right, at: control)
        default: break
        }
    }

    /// Takes Left and Right from a Kumori Link controller too, while a button here has focus.
    private func listen() {
        LinkNavigator.shared.focusedMove = focus.map { at in { direction in turned(direction, at: at) } }
    }

    /// Turns the banner when focus is already at that end of its buttons.
    private func turned(_ direction: LinkNavigator.Direction, at control: Control) -> Bool {
        guard banners.count > 1 else { return false }
        let last: Control = banner.session != nil ? .end : banner.game != nil ? .details : .play
        if direction == .left, control == .play { go(-1); alone = 0; return true }
        if direction == .right, control == last { go(1); alone = 0; return true }
        return false
    }

    private func go(_ by: Int) {
        let next = (turn + by + banners.count) % banners.count
        if focus == .end, banners[next].session == nil { focus = .details }
        turnedAt = Date()
        said = banner
        turn = next
        if let art = banner.game?.tvHero { ambient?.show(art, banner: true) }
        guard !reduced else { said = nil; return }
        withAnimation(.easeOut(duration: 0.13)) {
            there = false
            drift = CGFloat(-26 * by)
        } completion: {
            said = nil
            drift = CGFloat(52 * by)
            // On its own, or the two moves become one from where the old words were.
            Task { @MainActor in
                withAnimation(.spring(response: 0.5, dampingFraction: 0.92)) { drift = 0 }
                withAnimation(.easeOut(duration: 0.32)) { there = true }
            }
        }
    }
}

/// The banner's art, sharp at the top of Home. While focus is on another game further down,
/// the background shows that game and this art steps back, so the two never compete; it
/// returns with focus.
private struct HomeHeroArt: View {
    let source: TVArtworkSource
    let ambient: TVAmbient?
    /// The zoom source name Details opens the game's page from.
    let zoom: String

    var body: some View {
        if let ambient {
            Tracking(source: source, ambient: ambient, zoom: zoom)
        } else {
            art
        }
    }

    private var art: some View {
        TVBackdrop(source: source, crossing: 0.52)
            .tvZoomSource(zoom, art: source, radius: 0)
    }

    private struct Tracking: View {
        let source: TVArtworkSource
        @ObservedObject var ambient: TVAmbient
        let zoom: String
        @Environment(\.tvReduceMotion) private var reduced

        var body: some View {
            HomeHeroArt(source: source, ambient: nil, zoom: zoom)
                .opacity(ambient.onBanner ? 1 : 0)
                .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.9), value: ambient.onBanner)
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
                                     message: "Connect your game stores in GeForce NOW and your games will show up here.") {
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
                            Text(app.library.count == 1 ? "1 game" : "\(app.library.count.formatted()) games").font(TVType.callout).foregroundStyle(TVColor.tertiary)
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
                    } else if query.count < 2, !app.recent.isEmpty {
                        TVSectionHeader(title: "Recently played")
                        GameRows(games: Array(app.recent.prefix(8)), place: "recent", open: open)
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
