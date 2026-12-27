import SwiftUI

struct RootView: View {
    @EnvironmentObject private var app: AppModel
    @Environment(\.tvReduceMotion) private var reduced
    /// The opening is still over the first page.
    @State private var opening = true

    var body: some View {
        ZStack {
            TVColor.canvas.ignoresSafeArea()
            if app.loading {
                Color.clear
            } else if app.signedIn {
                MainView().transition(.opacity)
            } else {
                SignInView().transition(.opacity)
            }
            if opening { Splash(done: !app.loading) { opening = false } }
        }
        // One quiet cross-fade between signing in and the app. The first page is made under the
        // opening, which parts over it.
        .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.25), value: app.signedIn)
        // The library loads once more after signing in.
        .onChange(of: app.loading) { _, loading in if loading { opening = true } }
        .task { await app.start() }
        .background { StreamWatcher() }
    }
}

/// Puts the stream's screen up and takes it away. On its own, because it watches the player,
/// which changes several times a second during a stream: watched from the root, every one of
/// those worked out the screens underneath again.
private struct StreamWatcher: View {
    @EnvironmentObject private var app: AppModel
    @EnvironmentObject private var player: Player
    @EnvironmentObject private var settings: Settings

    var body: some View {
        Color.clear
            .accessibilityHidden(true)
            .onChange(of: player.active) { _, active in
                if active { StreamPresenter.show(player: player, settings: settings, app: app) } else { StreamPresenter.hide() }
            }
            .onChange(of: player.phase == .live) { _, live in
                // The picture covers everything now, and the stream needs the memory more.
                if live { TVImageCache.shared.trim() }
            }
    }
}

private struct PlayerKey: EnvironmentKey {
    static let defaultValue: Player? = nil
}

extension EnvironmentValues {
    /// The player, to start or end a stream from a screen that shows nothing of it. Watching
    /// it (`@EnvironmentObject`) redraws the screen several times a second during a stream.
    var player: Player? {
        get { self[PlayerKey.self] }
        set { self[PlayerKey.self] = newValue }
    }
}

/// The four places in the app, on the system tab bar so the Siri Remote works as people expect.
struct MainView: View {
    enum Tab: Int, Hashable {
        case home, library, search, settings

        var title: String {
            switch self {
            case .home: return "Home"
            case .library: return "Library"
            case .search: return "Search"
            case .settings: return "Settings"
            }
        }
    }

    @State private var tab: Tab
    @State private var detail: Game?
    /// The tile or hero the open game's page grew out of. It outlasts the page by a moment,
    /// so that tile stays open while focus finds its way back to it.
    @State private var detailSource: String?
    /// The open game's picture, drawn here under its page so it grows out of the tile.
    @State private var gameStage: GamePageStage?
    /// The springs of the game page, shared with the tiles under it: its neighbours make room
    /// as it grows, and the tile it came from catches it on the way back, after the page has
    /// gone.
    @State private var pageMotion = GamePageMotion()
    /// The last page is still being dismissed.
    @State private var closing = false
    /// A game opened while the last page was still being dismissed, to open next.
    @State private var queued: (Game, String)?
    /// Pages closed so far, so the end of an earlier one can't let go of a later one's tile.
    @State private var closes = 0
    /// The column focus is in on each page, so Up and Down go straight up and down.
    @State private var homeColumn = TVShelfColumn()
    @State private var libraryColumn = TVShelfColumn()
    @State private var searchColumn = TVShelfColumn()
    /// Every tile's place on screen, for the page to grow from.
    @State private var zoomSources = TVZoomSources()
    /// The blurred art behind every tab: the game that last had focus.
    @StateObject private var ambient = TVAmbient()
    @EnvironmentObject private var app: AppModel
    @Environment(\.tvReduceMotion) private var reduced
    /// Where Search and Settings start. Only fixtures set these.
    private let searchText: String
    private let settingsPath: [SettingsRoute]

    init(tab: Tab = .home, searchText: String = "", settingsPath: [SettingsRoute] = []) {
        _tab = State(initialValue: tab)
        self.searchText = searchText
        self.settingsPath = settingsPath
    }

    var body: some View {
        ZStack {
            MainBackground(ambient: ambient, settings: tab == .settings, motion: pageMotion)
            tabs
                // Never scaled under a page: scaling the tab view made the whole screen
                // jump and every tile resize as a page opened and closed (removed once
                // before, and brought back by the take 5 spec's "Home scales to 0.96").
                // The dark that comes up with the picture is enough.
            if let gameStage { GamePageStageView(stage: gameStage) }
        }
        .background { TabBarLight(title: tab.title, index: tab.rawValue) }
        .environment(\.tvAmbient, ambient)
        // Something to show from the first frame, before anything has focus, and once the
        // library arrives.
        .onAppear(perform: seedAmbient)
        .onChange(of: app.loaded) { _, _ in seedAmbient() }
    }

    private func seedAmbient() {
        guard ambient.source == .missing else { return }
        let running = app.sessions.first.flatMap { app.game(for: $0) }
        let first: Game? = running ?? app.featuredGame ?? app.shelves.first?.games.first
        if let first { ambient.set(first.tvHero) }
    }

    private var tabs: some View {
        TabView(selection: $tab) {
            HomeView(open: open, browse: { tab = .search }, active: tab == .home)
                .environment(\.tvShelfColumn, homeColumn)
                .tvTabEntrance(active: tab == .home)
                .tabItem { Text(Tab.home.title) }.tag(Tab.home)
            LibraryView(open: open, browse: { tab = .search })
                .environment(\.tvShelfColumn, libraryColumn)
                .tvTabEntrance(active: tab == .library)
                .tabItem { Text(Tab.library.title) }.tag(Tab.library)
            SearchView(open: open, initialText: searchText)
                .environment(\.tvShelfColumn, searchColumn)
                .tvTabEntrance(active: tab == .search)
                .tabItem { Text(Tab.search.title) }.tag(Tab.search)
            SettingsView(path: settingsPath)
                .tvTabEntrance(active: tab == .settings)
                .tabItem { Text(Tab.settings.title) }.tag(Tab.settings)
        }
        .environment(\.tvZoomSources, zoomSources)
        .environment(\.tvZoomHeldSource, detailSource)
        .environment(\.gamePageMotion, pageMotion)
        .environment(\.openGamePage) { g in open(g, from: "") }
        .fullScreenCover(item: $detail) { g in
            // The page draws its own arrival: it grows out of the tile that opened it, over
            // this screen, and shrinks back into that tile on Back. So the cover itself is
            // clear and comes and goes without the system's animation.
            // Its own identity per game, so nothing from the last page (leaving, focus,
            // its stage) can carry into the next one.
            DetailView(game: g, stage: gameStage) { closeDetail() }
                .id(g.id)
                .presentationBackground(.clear)
        }
        .onChange(of: detail == nil) { _, gone in if gone { pageTakenDown() } }
    }

    /// Back pressed before focus has reached a new page goes to the system, which takes the page
    /// down without asking it. Its picture is drawn here and stayed up: a game's art with no words
    /// and no buttons, over a screen where Select did nothing. Sends the picture home instead.
    private func pageTakenDown() {
        // `closeDetail` clears both at once, so a picture still here was left behind.
        guard detail == nil, let stage = gameStage else { return }
        let finish: () -> Void = { if gameStage === stage { closeDetail() } }
        if !reduced, let tile = stage.currentTile() {
            stage.retarget(tile)
            stage.motion.close(then: finish)
        } else {
            stage.motion.fadeOut(reduced: reduced, then: finish)
        }
        // The page may still have been arriving, and start its opening over this.
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(1500))
            finish()
        }
    }

    private func open(_ g: Game, from source: String) {
        // Play and then Details, quickly: the stream's screen is on its way up, and a page
        // can't be presented under it. Only its picture came up, and stayed for seconds.
        guard !StreamPresenter.isShowing else {
            queued = nil
            return
        }
        // A page still closing can't be replaced yet: presenting while the last one is being
        // dismissed is dropped by the system, which left only the picture on screen, no words,
        // and nothing to press Back on.
        guard detail == nil, gameStage == nil, !closing else {
            // Pressed while the last page is still going away: open this one as soon as
            // the system lets a new page come up, instead of dropping the press.
            queued = (g, source)
            return
        }
        queued = nil
        let stage = GamePageStage(game: g, origin: zoomSources.sources[source], motion: pageMotion)
        withTransaction(\.disablesAnimations, true) {
            detailSource = source
            gameStage = stage
            detail = g
        }
        // Backstop: if the page still hasn't come up, take its picture away again.
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(2500))
            // The ordinary way out, which also opens a game picked in the meantime.
            if gameStage === stage, !stage.presented { closeDetail() }
        }
    }

    private func closeDetail() {
        withTransaction(\.disablesAnimations, true) {
            detail = nil
            gameStage = nil
        }
        closing = true
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(350))
            closing = false
            if let next = queued {
                queued = nil
                open(next.0, from: next.1)
            }
        }
        // Let focus land back on the tile before it may close. By then the same game can have
        // been opened and closed again, and the later close lets go of the tile instead.
        closes += 1
        let this = closes
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(600))
            if detail == nil, closes == this { detailSource = nil }
        }
    }
}

/// What is behind the tabs. A view of its own, so the page's motion stopping and starting it
/// redraws nothing else.
private struct MainBackground: View {
    let ambient: TVAmbient
    /// Settings is the tab on screen.
    let settings: Bool
    let motion: GamePageMotion
    @EnvironmentObject private var choices: Settings
    /// Off the screen under a stream.
    @State private var away = false

    var body: some View {
        TVAmbientBackdrop(ambient: ambient, dynamic: choices.dynamicBackground, quiet: settings, covered: motion.covers || away)
            .onAppear { away = false; ambient.frosts = choices.dynamicBackground }
            .onDisappear { away = true }
            .onChange(of: choices.dynamicBackground) { _, now in ambient.frosts = now }
    }
}

/// Device-code sign-in: instructions and the code on the left, the QR code on the right.
/// Both columns have their final size from the first frame, so nothing moves when the code
/// arrives.
struct SignInView: View {
    @EnvironmentObject private var app: AppModel
    @State private var qrImage: UIImage?
    @Environment(\.tvReduceMotion) private var reduced

    private static let qrSide: CGFloat = 400

    var body: some View {
        HStack(alignment: .center, spacing: 120) {
            VStack(alignment: .leading, spacing: TVTokens.group) {
                Image("Wordmark")
                    .resizable()
                    .scaledToFit()
                    .frame(width: 260, alignment: .leading)
                    .accessibilityLabel("Kumori")
                Text("Sign in to GeForce NOW")
                    .font(TVType.title)
                    .foregroundStyle(TVColor.primary)
                    .accessibilityAddTraits(.isHeader)
                Text("Scan the QR code, or enter the code at the address below.")
                    .font(TVType.body)
                    .foregroundStyle(TVColor.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                codeBox.padding(.top, TVTokens.medium)
                Text(app.signInNote ?? " ")
                    .font(TVType.callout)
                    .foregroundStyle(TVColor.secondary)
                    .lineLimit(2)
                    .opacity(app.signInNote == nil ? 0 : 1)
                Button { app.beginSignIn() } label: { Label("Get a New Code", systemImage: "arrow.clockwise") }
                    .accessibilityIdentifier("signin-new-code")
            }
            .frame(width: 860, alignment: .leading)

            VStack(spacing: TVTokens.medium) {
                qr
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .padding(.horizontal, TVTokens.safeX)
        .animation(TVMotion.artFade(reduced: reduced), value: app.challenge?.userCode)
        .onAppear { app.beginSignIn() }
    }

    /// The address and code, in a box that keeps its size while the code is fetched.
    private var codeBox: some View {
        VStack(alignment: .leading, spacing: TVTokens.medium) {
            if let c = app.challenge {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Go to").font(TVType.detail).foregroundStyle(TVColor.tertiary)
                    Text(c.verificationUri.replacingOccurrences(of: "https://", with: ""))
                        .font(TVType.shelf)
                        .foregroundStyle(TVColor.primary)
                        .lineLimit(1)
                        .minimumScaleFactor(0.7)
                }
                VStack(alignment: .leading, spacing: 4) {
                    Text("Enter code").font(TVType.detail).foregroundStyle(TVColor.tertiary)
                    Text(Self.spaced(c.userCode))
                        .font(TVType.hero.monospaced())
                        .foregroundStyle(TVColor.primary)
                        .lineLimit(1)
                        .minimumScaleFactor(0.6)
                        .accessibilityLabel(c.userCode.map(String.init).joined(separator: " "))
                }
            } else {
                HStack(spacing: TVTokens.group) {
                    ProgressView()
                    Text("Getting a sign-in code\u{2026}")
                        .font(TVType.body)
                        .foregroundStyle(TVColor.secondary)
                }
                .frame(maxHeight: .infinity)
            }
        }
        .padding(.horizontal, 40)
        .padding(.vertical, 32)
        .frame(width: 860, height: 260, alignment: .leading)
        .tvSurface(.grouped)
    }

    @ViewBuilder private var qr: some View {
        let shape = RoundedRectangle(cornerRadius: TVTokens.panelRadius, style: .continuous)
        ZStack {
            if app.challenge != nil, let image = qrImage {
                shape.fill(Color.white)
                Image(uiImage: image)
                    .interpolation(.none)
                    .resizable()
                    .scaledToFit()
                    // The quiet zone the scanner needs.
                    .padding(32)
                    .accessibilityLabel("QR code for signing in")
                    .transition(.opacity)
            } else {
                shape.fill(TVColor.placeholder)
            }
        }
        .frame(width: Self.qrSide, height: Self.qrSide)
        // Drawn once per code, not on every redraw of the sign-in screen.
        .task(id: app.challenge?.verificationUriComplete) {
            qrImage = app.challenge.flatMap { QRCode.image($0.verificationUriComplete) }
        }
    }

    /// "ABCD1234" as "ABCD 1234", easier to read across a room.
    static func spaced(_ code: String) -> String {
        guard code.count == 8, !code.contains(" "), !code.contains("-") else { return code }
        return String(code.prefix(4)) + " " + String(code.suffix(4))
    }
}

enum QRCode {
    private static let context = CIContext()

    static func image(_ text: String) -> UIImage? {
        guard let filter = CIFilter(name: "CIQRCodeGenerator") else { return nil }
        filter.setValue(Data(text.utf8), forKey: "inputMessage")
        filter.setValue("M", forKey: "inputCorrectionLevel")
        guard let out = filter.outputImage?.transformed(by: CGAffineTransform(scaleX: 12, y: 12)),
              let cg = context.createCGImage(out, from: out.extent) else { return nil }
        return UIImage(cgImage: cg)
    }
}
