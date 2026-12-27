import SwiftUI

@main
struct KumoriApp: App {
    // Held, not watched. The player changes several times a second during a stream, and every
    // change to a `StateObject` here worked the whole app out again. The views that show
    // these watch them themselves.
    @State private var settings: Settings
    @State private var app: AppModel
    @State private var player: Player
    @State private var controllers = ControllerCenter()
    @Environment(\.scenePhase) private var scenePhase

    init() {
        let settings = Settings()
        let app = AppModel()
        _settings = State(initialValue: settings)
        _app = State(initialValue: app)
        _player = State(initialValue: Player(app: app, settings: settings))
        // Hands back the TV's own HDMI mode if the last run quit while holding 120 Hz.
        HDMIMode.start()
        Splash.prewarm()
        TVShaders.prewarm()
    }

    var body: some Scene {
        WindowGroup {
            #if DEBUG
            // Debug builds launched with -fixture show one synthetic screen instead of the app.
            // See Fixtures/FixtureRouter.swift. Release builds don't contain this branch.
            if let fixture = FixtureConfig.launched {
                FixtureRoot(config: fixture)
            } else {
                root
            }
            #else
            root
            #endif
        }
        // Pressing Home suspends the app, which would freeze the stream with the last
        // controller state still held on the rig. Leave cleanly instead; the game keeps
        // running in the cloud and shows up on Home to resume.
        .onChange(of: scenePhase) { _, now in
            if now == .background, player.active { player.background() }
            if now == .active { Task { await app.cameBack() } }
        }
    }

    private var root: some View {
        RootView()
            .environmentObject(settings)
            .environmentObject(app)
            .environmentObject(player)
            .environmentObject(controllers)
            .environment(\.player, player)
            .preferredColorScheme(.dark)
            .tvAccessibilityBridge()
            // The local JSON API, on port 8090 for as long as Kumori is open.
            .onAppear { LocalAPI.shared.start(app: app, player: player, settings: settings, controllers: controllers) }
    }
}
