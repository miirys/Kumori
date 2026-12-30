#if DEBUG
import SwiftUI

/// The real app screens (RootView, Browse, SettingsView, StreamView) with the real models,
/// seeded from `CatalogueFixtures`. Fixtures named `app-…` show these, so CI can photograph
/// every screen a person sees without an account, a network or an Apple TV.
///
/// Nothing here draws its own UI: each case builds the same view the app shows and only
/// decides what the models hold.
@MainActor
struct AppScreenFixture: View {
    let name: String
    @StateObject private var settings: Settings
    @StateObject private var app: AppModel
    @StateObject private var player: Player
    @StateObject private var controllers = ControllerCenter()
    @Environment(\.dynamicTypeSize) private var typeSize

    static var all: [String] { AppScreenNames.all }


    init(name: String) {
        self.name = name
        let settings = Settings()
        let app = AppModel()
        let player = Player(app: app, settings: settings)
        Self.seed(name, settings: settings, app: app, player: player)
        _settings = StateObject(wrappedValue: settings)
        _app = StateObject(wrappedValue: app)
        _player = StateObject(wrappedValue: player)
    }

    var body: some View {
        screen
            .environmentObject(settings)
            .environmentObject(app)
            .environmentObject(player)
            .environmentObject(controllers)
            .environment(\.player, player)
    }

    @ViewBuilder private var screen: some View {
        switch name {
        case "app-splash": ZStack { TVColor.canvas.ignoresSafeArea(); Splash(done: false) {} }
        case "app-opening": OpeningFixture()
        case "app-signin", "app-signin-waiting", "app-signin-declined": SignInView()
        case "app-home", "app-home-running", "app-home-loading", "app-home-empty", "app-home-error":
            MainView(tab: .home)
        case "app-library", "app-library-empty": MainView(tab: .library)
        case "app-search": MainView(tab: .search, searchText: "lantern")
        case "app-search-start": MainView(tab: .search)
        case "app-search-none": MainView(tab: .search, searchText: "zephyr")
        case "app-search-error": MainView(tab: .search, searchText: "hollow")
        case "app-detail": detail("fx-lanternfall")
        case "app-detail-running": detail("fx-tidebreaker")
        case "app-detail-long": detail("fx-long-title")
        case "app-settings": MainView(tab: .settings)
        case "app-settings-stream": MainView(tab: .settings, settingsPath: [.stream])
        case "app-settings-mode": MainView(tab: .settings, settingsPath: [.stream, .mode])
        case "app-settings-resolution": MainView(tab: .settings, settingsPath: [.stream, .resolution])
        case "app-settings-save-profile": MainView(tab: .settings, settingsPath: [.stream, .saveProfile])
        case "app-settings-multiplier": MainView(tab: .settings, settingsPath: [.dlss, .dlssFrames])
        case "app-settings-codec": MainView(tab: .settings, settingsPath: [.stream, .codec])
        case "app-settings-dlss": MainView(tab: .settings, settingsPath: [.dlss])
        case "app-settings-account": MainView(tab: .settings, settingsPath: [.account])
        case "app-settings-about": MainView(tab: .settings, settingsPath: [.about])
        case "app-settings-controllers": MainView(tab: .settings, settingsPath: [.controllers])
        case "app-settings-link", "app-settings-link-lost": MainView(tab: .settings, settingsPath: [.controllers])
        case "app-settings-debug": MainView(tab: .settings, settingsPath: [.about, .debug])
        case "app-settings-playing": MainView(tab: .settings, settingsPath: [.playing])
        case "app-settings-appearance": MainView(tab: .settings, settingsPath: [.appearance])
        case "app-settings-picture": MainView(tab: .settings, settingsPath: [.account, .picture])
        case "app-settings-playtime": MainView(tab: .settings, settingsPath: [.playtime])
        case "app-stream-keyboard":
            ZStack {
                Color.black.ignoresSafeArea()
                StreamKeyboard {}
            }
        default:
            // The stream screens: the overlay over a stand-in for the video.
            ZStack {
                Color.black.ignoresSafeArea()
                if player.phase == .live, let g = player.game {
                    // Stands back as `StreamController` has the picture do, for the Overlay page.
                    TVArtwork(source: g.tvHero, title: "", titleOnPlaceholder: false, fill: true)
                        .clipShape(RoundedRectangle(cornerRadius: player.asksEnd ? 35 : player.framed ? 43 : 0, style: .continuous))
                        .scaleEffect(player.asksEnd ? EndSessionUnderPicture.picture.width / 1920 : player.framed ? (typeSize.isAccessibilitySize ? 780.0 : 980.0) / 1920 : 1)
                        .offset(x: player.framed && !player.asksEnd ? (typeSize.isAccessibilitySize ? 490 : 390) : 0,
                                y: player.asksEnd ? EndSessionUnderPicture.picture.midY - 540 : 0)
                        .ignoresSafeArea()
                }
                StreamOverlay()
            }
        }
    }

    @ViewBuilder private func detail(_ id: String) -> some View {
        if let g = CatalogueFixtures.game(id: id) {
            DetailView(game: g) {}
        }
    }

    // MARK: Seeding

    private static let membership = Membership(
        tier: "Ultimate",
        modes: [AllowedMode(width: 3840, height: 2160, fps: 120), AllowedMode(width: 2560, height: 1440, fps: 120)],
        hoursLeft: 86, hoursTotal: 115, unlimited: false, frameMultipliers: ["3X", "4X"]
    )

    private static let regions = [
        Region(name: "US West", url: "https://us-west.example.invalid"),
        Region(name: "US Central", url: "https://us-central.example.invalid"),
        Region(name: "Europe West", url: "https://eu-west.example.invalid"),
    ]

    private static let challenge = DeviceChallenge(
        deviceCode: "fixture-device-code", userCode: "KMRI7Q4X",
        verificationUri: "https://login.example.com/device",
        verificationUriComplete: "https://login.example.com/device?code=KMRI7Q4X",
        interval: 5, expiresAt: CatalogueFixtures.now.addingTimeInterval(600)
    )

    private static func session(_ appId: String) -> ActiveSession {
        ActiveSession(sessionId: "fx-session-\(appId)", appId: appId, base: "https://example.invalid", host: nil)
    }

    private static func seed(_ name: String, settings: Settings, app: AppModel, player: Player) {
        settings.mode = StreamMode(resolution: .qhd, fps: 60)
        settings.codec = .auto
        settings.bitrateChoice = 0
        settings.region = ""
        settings.showStats = name == "app-stream-live" || name == "app-stream-live-compact"
        settings.statsDetailed = name == "app-stream-live"
        settings.dlssModel = .recommended
        settings.dlssQuality = .quality
        settings.dlssRays = .game
        settings.dlssFramesModel = .game
        settings.dlssFrames = .game
        settings.dynamicBackground = name != "app-settings-appearance"
        settings.portraits = name == "app-settings-picture" ? [CatalogueFixtures.profile.userId: "fixture://art/4"] : [:]
        settings.saveGameSettings = true

        var s = AppModel.FixtureState()
        s.profile = CatalogueFixtures.profile
        s.membership = membership
        s.library = CatalogueFixtures.games
        s.shelves = CatalogueFixtures.shelves
        s.regions = regions

        switch name {
        case "app-splash":
            s.loading = true
            s.signedIn = false
        case "app-signin":
            s.signedIn = false
            s.challenge = challenge
        case "app-signin-waiting":
            s.signedIn = false
        case "app-signin-declined":
            s.signedIn = false
            s.challenge = challenge
            s.signInNote = "The sign-in was declined, so here\u{2019}s a new code"
        case "app-home-running", "app-detail-running", "app-library":
            s.sessions = [session("fx-tidebreaker")]
        case "app-home-loading":
            s.loaded = false
            s.library = []
            s.shelves = []
        case "app-home-empty", "app-library-empty":
            s.library = []
            s.shelves = []
        case "app-home-error":
            s.loaded = false
            s.library = []
            s.shelves = []
            s.problem = "The request timed out."
        case "app-search-error":
            s.searchFails = true
        case "app-settings-playtime":
            s.playSessions = CatalogueFixtures.playSessions
        default:
            break
        }
        app.applyFixture(s)

        switch name {
        case "app-settings-link", "app-stream-live":
            KumoriLink.shared.applyFixture("Living Room Box", roundTripMs: 3.4, pads: [0: .neutral])
        case "app-settings-link-lost":
            KumoriLink.shared.applyFixture("Living Room Box", status: .lost)
        default:
            break
        }

        let game = CatalogueFixtures.game(id: "fx-lanternfall")
        switch name {
        case "app-stream-starting":
            player.applyFixture(phase: .starting("Requesting a rig"), game: game)
        case "app-stream-queued":
            player.applyFixture(phase: .queued(7), game: game)
        case "app-stream-connecting":
            player.applyFixture(phase: .connecting("Waiting for video"), game: game)
        case "app-stream-live", "app-stream-live-compact", "app-stream-live-trouble":
            var stats = StreamStats()
            stats.width = 2560
            stats.height = 1440
            stats.fps = 59.9
            stats.codec = "AV1"
            stats.bitrateMbps = 38.4
            stats.rttMs = 21
            stats.decodeMs = 3.2
            stats.lossPct = 0.04
            stats.packetsLost = 37
            stats.jitterMs = 1.8
            stats.framesDecoded = 93_412
            stats.framesDropped = 4
            stats.targetFps = 60
            stats.refreshHz = 60
            settings.statsCorner = .topRight
            if name == "app-stream-live-trouble" {
                settings.showStats = true
                settings.statsDetailed = true
                stats.lossPct = 2.6
                stats.rttMs = 64
            }
            player.applyFixture(phase: .live, game: game, stats: stats,
                                notice: "Your Performance membership goes up to 1440p at 60 fps", liveFor: 1_560,
                                sampleDlss: [DlssLine(name: "Super Resolution", value: "Preset K, on"),
                                             DlssLine(name: "Frame Generation", value: "Recommended, 3x")])
        case "app-stream-menu":
            player.applyFixture(phase: .live, game: game, menuOpen: true, liveFor: 2_700)
        case "app-stream-menu-filters":
            player.applyFixture(phase: .live, game: game, menuOpen: true, liveFor: 27_000)
            player.filters.edit { for id in ["details", "color", "vignette"] { $0.add(id) } }
        case "app-stream-ended":
            player.applyFixture(phase: .ended("No input for 30 minutes", error: false), game: game)
        case "app-stream-taken":
            player.applyFixture(phase: .ended("Playing here takes it back from there.", error: true), game: game, takenOver: true)
        case "app-stream-error":
            player.applyFixture(phase: .ended("The connection to the rig was lost.", error: true), game: game)
        case "app-stream-error-running":
            // All four buttons: the game may still be running, and a safer mode is on offer.
            player.applyFixture(phase: .ended("The connection to the rig was lost.", error: true), game: game,
                                resumed: session("fx-lanternfall"))
        case "app-stream-idle":
            player.applyFixture(phase: .live, game: game, liveFor: 5_400, idleLeft: 104)
        case "app-stream-notice":
            player.applyFixture(phase: .live, game: game, notice: "Xbox Wireless Controller connected as player 1", liveFor: 60)
        case "app-settings-debug":
            var last = StreamStats()
            last.width = 2560
            last.height = 1440
            last.fps = 59.9
            last.codec = "H265"
            last.bitrateMbps = 44.6
            last.rttMs = 19
            last.lossPct = 0.04
            last.decodeMs = 2.8
            last.framesDecoded = 184_212
            last.packetsReceived = 1_402_377
            var input = InputStats()
            input.version = 3
            input.sent = 52_118
            input.early = 12
            player.applyFixture(phase: nil, game: nil, lastStats: last, lastInput: input)
        default:
            break
        }
    }
}

/// The `app-…` fixture names, outside the main actor so the router's list can use them.
enum AppScreenNames {
    static let all = [
        "app-splash", "app-signin", "app-signin-waiting", "app-signin-declined",
        "app-home", "app-home-running", "app-home-loading", "app-home-empty", "app-home-error",
        "app-library", "app-library-empty",
        "app-search", "app-search-start", "app-search-none", "app-search-error",
        "app-detail", "app-detail-running", "app-detail-long",
        "app-settings", "app-settings-stream", "app-settings-link", "app-settings-link-lost", "app-settings-mode", "app-settings-resolution", "app-settings-save-profile",
        "app-settings-multiplier", "app-settings-codec",
        "app-settings-dlss", "app-settings-account", "app-settings-about", "app-settings-controllers",
        "app-settings-debug", "app-opening", "app-settings-playing", "app-settings-appearance", "app-settings-picture",
        "app-stream-starting", "app-stream-queued", "app-stream-connecting",
        "app-stream-live", "app-stream-live-compact", "app-stream-menu", "app-stream-ended", "app-stream-taken", "app-stream-error",
        "app-stream-error-running", "app-stream-idle", "app-stream-notice", "app-stream-keyboard",
        "app-settings-playtime",
        "app-stream-live-trouble", "app-stream-menu-filters",
    ]
}

/// The opening over Home, held on the cloud for a moment first so a screenshot can catch it part.
private struct OpeningFixture: View {
    @State private var done = false
    @State private var over = false

    var body: some View {
        ZStack {
            TVColor.canvas.ignoresSafeArea()
            MainView(tab: .home)
            if !over { Splash(done: done) { over = true } }
        }
        .task {
            try? await Task.sleep(for: .seconds(4))
            done = true
        }
    }
}
#endif
