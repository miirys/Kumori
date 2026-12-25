import SwiftUI

struct RootView: View {
    @EnvironmentObject private var app: AppModel
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        ZStack {
            TVColor.canvas.ignoresSafeArea()
            if app.loading {
                Splash().transition(.opacity)
            } else if app.signedIn {
                MainView().transition(.opacity)
            } else {
                SignInView().transition(.opacity)
            }
        }
        // One quiet cross-fade between the three states. No zoom.
        .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.25), value: app.loading)
        .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.25), value: app.signedIn)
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
    enum Tab: Hashable { case home, library, search, settings }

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
    /// The column focus is in on each page, so Up and Down go straight up and down.
    @State private var homeColumn = TVShelfColumn()
    @State private var libraryColumn = TVShelfColumn()
    @State private var searchColumn = TVShelfColumn()
    /// Tells the tile a page came from to take focus back.
    @State private var focusReturn: FocusReturn?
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
            HomeView(open: open, browse: { tab = .search })
                .environment(\.tvShelfColumn, homeColumn)
                .tvTabEntrance(active: tab == .home)
                .onExitCommand(perform: pageBack)
                .tabItem { Text("Home") }.tag(Tab.home)
            LibraryView(open: open, browse: { tab = .search })
                .environment(\.tvShelfColumn, libraryColumn)
                .tvTabEntrance(active: tab == .library)
                .onExitCommand(perform: pageBack)
                .tabItem { Text("Library") }.tag(Tab.library)
            SearchView(open: open, initialText: searchText)
                .environment(\.tvShelfColumn, searchColumn)
                .tvTabEntrance(active: tab == .search)
                .onExitCommand(perform: pageBack)
                .tabItem { Text("Search") }.tag(Tab.search)
            SettingsView(path: settingsPath)
                .tvTabEntrance(active: tab == .settings)
                .onExitCommand(perform: pageBack)
                .tabItem { Text("Settings") }.tag(Tab.settings)
        }
        .environment(\.tvZoomSources, zoomSources)
        .environment(\.tvZoomHeldSource, detailSource)
        .environment(\.gamePageMotion, pageMotion)
        .environment(\.openGamePage) { g in open(g, from: "") }
        .environment(\.gamePageBack, pageBack)
        .environment(\.focusReturn, focusReturn)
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

    /// What Back does under a page that is up, or on its way in or out; nil without one, which
    /// leaves Back to the tab bar. For the first moments of a page focus is still on the tile
    /// underneath, and the tab view took the press: the page went, and focus landed on the tab
    /// bar, one Back from leaving the app.
    private var pageBack: (() -> Void)? {
        guard let stage = gameStage else { return nil }
        return {
            focusNote("pageBack detail=\(detail != nil) back=\(stage.back != nil)")
            // Already going: nothing more to do, and nothing for the tab bar either.
            guard detail != nil else { return }
            if let back = stage.back {
                back()
            } else {
                withTransaction(\.disablesAnimations, true) { detail = nil }
            }
        }
    }

    /// Back pressed before focus has reached a new page goes to the system, which takes the page
    /// down without asking it. Its picture is drawn here and stayed up: a game's art with no words
    /// and no buttons, over a screen where Select did nothing. Sends the picture home instead.
    private func pageTakenDown() {
        // `closeDetail` clears both at once, so a picture still here was left behind.
        guard detail == nil, let stage = gameStage else { return }
        focusNote("pageTakenDown")
        stage.back = nil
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
        focusNote("open \(source)")
        let stage = GamePageStage(game: g, origin: zoomSources.sources[source], motion: pageMotion)
        withTransaction(\.disablesAnimations, true) {
            focusReturn = nil
            detailSource = source
            gameStage = stage
            detail = g
        }
        // Backstop: if the page still hasn't come up, take its picture away again.
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(2500))
            guard gameStage === stage, !stage.presented else { return }
            withTransaction(\.disablesAnimations, true) {
                detail = nil
                gameStage = nil
                // Focus never left the tile, so it needn't be held open any longer.
                if detailSource == source { detailSource = nil }
            }
        }
    }

    private func closeDetail() {
        gameStage?.back = nil
        let early = gameStage?.focused == false
        focusNote("closeDetail early=\(early) queued=\(queued != nil)")
        withTransaction(\.disablesAnimations, true) {
            detail = nil
            gameStage = nil
            focusReturn = FocusReturn(early: early)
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
        // Let focus land back on the tile before it may close.
        let source = detailSource
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(600))
            if detail == nil, detailSource == source { detailSource = nil }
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

    var body: some View {
        TVAmbientBackdrop(ambient: ambient, covered: motion.covers)
        // Settings sits on black with drifting light instead of a game's art.
        TVGlowBackdrop(visible: settings, covered: motion.covers)
    }
}

/// The wordmark, still, while the saved sign-in is checked. It is on screen for a moment, so
/// it doesn't perform.
struct Splash: View {
    var body: some View {
        Image("Wordmark")
            .resizable()
            .scaledToFit()
            .frame(width: 420)
            .accessibilityLabel("Kumori")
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
