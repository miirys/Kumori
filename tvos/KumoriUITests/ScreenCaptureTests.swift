import XCTest

/// One screenshot per fixture state (T01, D01–D06). Run on the tvOS Simulator; the PNGs land
/// in the result bundle and, on CI, in the `kumori-tvos-captures` artifact.
final class ScreenCaptureTests: XCTestCase {
    /// Capture name, fixture, extra launch arguments.
    static let captures: [(String, String, [String])] = [
        ("01-gallery", "gallery", []),
        ("02-home", "home", []),
        ("03-home-focus-running", "home", ["-focus", "fx-tidebreaker"]),
        ("04-home-safe-frame", "home", ["-safeFrame", "1"]),
        ("05-home-large-text", "home", ["-typeSize", "ax3"]),
        ("06-home-reduced", "home", ["-reduceMotion", "1", "-reduceTransparency", "1"]),
        ("07-home-loading", "home-loading", []),
        ("08-home-error", "home-error", []),
        ("09-shelves", "shelves", []),
        ("10-shelves-safe-frame", "shelves", ["-safeFrame", "1"]),
        ("11-art-load", "art-load", []),
        ("12-library", "library", []),
        ("13-library-focus-long-title", "library", ["-focus", "fx-long-title"]),
        ("14-library-large-text", "library", ["-typeSize", "ax3"]),
        ("15-library-empty", "library-empty", []),
        ("16-detail", "detail", []),
        ("17-detail-long-title", "detail-long", []),
        ("18-detail-long-title-large-text", "detail-long", ["-typeSize", "ax3"]),
        ("19-detail-running", "detail-running", []),
        ("20-confirm-end", "confirm-end", ["-openDialog"]),
        ("21-materials", "materials", []),
        ("22-materials-opaque", "materials", ["-reduceTransparency", "1"]),
    ]

    /// The real app screens with fixture data (U01–U12): every page a person can reach.
    static let appCaptures: [(String, String, [String])] = [
        ("app-01-splash", "app-splash", []),
        ("app-02-signin", "app-signin", []),
        ("app-03-signin-waiting", "app-signin-waiting", []),
        ("app-04-signin-declined", "app-signin-declined", []),
        ("app-05-home", "app-home", []),
        ("app-06-home-running", "app-home-running", []),
        ("app-07-home-shelves", "app-home", ["-press", "down"]),
        ("app-08-home-loading", "app-home-loading", []),
        ("app-09-home-empty", "app-home-empty", []),
        ("app-10-home-error", "app-home-error", []),
        ("app-11-library", "app-library", []),
        ("app-12-library-large-text", "app-library", ["-typeSize", "ax3"]),
        ("app-13-library-empty", "app-library-empty", []),
        ("app-14-search-start", "app-search-start", []),
        ("app-15-search-results", "app-search", []),
        ("app-16-search-none", "app-search-none", []),
        ("app-17-search-error", "app-search-error", []),
        ("app-18-detail", "app-detail", []),
        ("app-19-detail-running", "app-detail-running", []),
        ("app-20-detail-long-title", "app-detail-long", []),
        ("app-21-settings", "app-settings", []),
        ("app-22-settings-stream", "app-settings-stream", []),
        ("app-22b-settings-mode", "app-settings-mode", []),
        ("app-22c-settings-save-profile", "app-settings-save-profile", []),
        ("app-23-settings-resolution", "app-settings-resolution", []),
        ("app-24-settings-codec", "app-settings-codec", []),
        ("app-25-settings-dlss", "app-settings-dlss", []),
        ("app-25b-settings-multiplier", "app-settings-multiplier", []),
        ("app-26-settings-account", "app-settings-account", []),
        ("app-27-settings-about", "app-settings-about", []),
        ("app-27b-settings-controllers", "app-settings-controllers", []),
        ("app-27d-settings-link", "app-settings-link", ["-press", "down3"]),
        ("app-27e-settings-link-lost", "app-settings-link-lost", ["-press", "down"]),
        ("app-27c-settings-debug", "app-settings-debug", []),
        ("app-28-stream-starting", "app-stream-starting", []),
        ("app-29-stream-queued", "app-stream-queued", []),
        ("app-30-stream-connecting", "app-stream-connecting", []),
        ("app-31-stream-live-stats", "app-stream-live", []),
        ("app-31b-stream-live-compact", "app-stream-live-compact", []),
        ("app-32-stream-menu", "app-stream-menu", []),
        ("app-33-stream-ended", "app-stream-ended", []),
        ("app-34-stream-error", "app-stream-error", []),
        ("app-34b-stream-taken", "app-stream-taken", []),
        ("app-35-home-reduced", "app-home", ["-reduceMotion", "1", "-reduceTransparency", "1"]),
        ("app-36-stream-menu-opaque", "app-stream-menu", ["-reduceTransparency", "1"]),
        ("app-37-settings-focused", "app-settings", ["-press", "down1"]),
        ("app-38-settings-stream-focused", "app-settings-stream", ["-press", "down1"]),
        // Select on a category moves focus into its page.
        ("app-39-settings-entering", "app-settings", ["-press", "down1", "-select"]),
        ("app-40-settings-entered", "app-settings", ["-press", "down1", "-select", "-settle"]),
        // Mid-transition: a game's page zooming out of the tile that opened it.
        ("app-41-detail-zoom", "app-home", ["-press", "down", "-select"]),
        ("app-42-detail-opened", "app-home", ["-press", "down", "-select", "-settle"]),
        // A choice page sliding in over its category, and settled.
        ("app-43-settings-push", "app-settings-stream", ["-select"]),
        ("app-44-settings-pushed", "app-settings-stream", ["-select", "-settle"]),
        ("app-45-stream-menu-end", "app-stream-menu", ["-press", "down"]),
        ("app-46-library-focused", "app-library", ["-press", "down1"]),
        ("app-47-stream-error-running", "app-stream-error-running", []),
        ("app-48-stream-idle", "app-stream-idle", []),
        ("app-49-stream-notice", "app-stream-notice", []),
        ("app-50-stream-keyboard", "app-stream-keyboard", []),
        ("app-51-settings-playtime", "app-settings-playtime", []),
        ("app-51b-settings-playing", "app-settings-playing", []),
        ("app-51c-settings-appearance", "app-settings-appearance", []),
        ("app-51d-settings-picture", "app-settings-picture", []),
        ("app-51e-settings-foot", "app-settings", ["-press", "foot"]),
        ("app-52-stream-menu-large-text", "app-stream-menu", ["-typeSize", "ax3"]),
        ("app-53-detail-large-text", "app-detail-running", ["-typeSize", "ax3"]),
        ("app-54-settings-large-text", "app-settings-stream", ["-typeSize", "ax3"]),
        ("app-55-stream-error-large-text", "app-stream-error-running", ["-typeSize", "ax3"]),
        ("app-56-detail-opaque", "app-detail", ["-reduceTransparency", "1"]),
        ("app-57-settings-opaque", "app-settings-stream", ["-reduceTransparency", "1"]),
        ("app-58-stream-error-opaque", "app-stream-error", ["-reduceTransparency", "1"]),
        ("app-59-stream-live-opaque", "app-stream-live", ["-reduceTransparency", "1"]),
    ]

    func testCaptureEveryAppScreen() {
        for (name, fixture, extra) in Self.appCaptures {
            var args = extra
            var presses: [XCUIRemote.Button] = []
            if let i = args.firstIndex(of: "-press") {
                if args[i + 1] == "down" { presses = [.down, .down] }
                if args[i + 1] == "down1" { presses = [.down] }
                if args[i + 1] == "down3" { presses = [.down, .down, .down] }
                // Past the categories, to Sign Out.
                if args[i + 1] == "foot" { presses = Array(repeating: .down, count: 10) }
                args.removeSubrange(i...(i + 1))
            }
            let select = args.contains("-select")
            let settle = args.contains("-settle")
            args.removeAll { $0 == "-select" || $0 == "-settle" }
            let app = FixtureHarness.launch(fixture, args)
            for p in presses { FixtureHarness.press(p) }
            if select {
                Thread.sleep(forTimeInterval: 0.6)
                XCUIRemote.shared.press(.select)
                // Caught part way through the page's arrival, unless asked to let it settle.
                Thread.sleep(forTimeInterval: settle ? 1.5 : 0.2)
            } else {
                Thread.sleep(forTimeInterval: 1.0)
            }
            FixtureHarness.capture(name, in: self)
            app.terminate()
        }
    }

    /// The opening parting over Home, and the banner turning, frame by frame.
    func testCaptureOpeningAndBanner() {
        var app = FixtureHarness.launch("app-opening")
        for i in 0..<16 {
            FixtureHarness.capture("open-\(String(format: "%02d", i))", in: self)
            Thread.sleep(forTimeInterval: 0.1)
        }
        app.terminate()
        app = FixtureHarness.launch("app-home")
        FixtureHarness.press(.down)
        XCUIRemote.shared.press(.left)
        for i in 0..<4 {
            Thread.sleep(forTimeInterval: 0.15)
            FixtureHarness.capture("banner-\(i)-turning", in: self)
        }
        Thread.sleep(forTimeInterval: 1.5)
        FixtureHarness.capture("banner-4-turned", in: self)
        // A tile's lights on their way round, and at rest.
        FixtureHarness.press(.down)
        XCUIRemote.shared.press(.right)
        for i in 0..<4 {
            Thread.sleep(forTimeInterval: 0.12)
            FixtureHarness.capture("tile-\(i)-arriving", in: self)
        }
        // Unoptimised, the simulator takes seconds to frost a background.
        Thread.sleep(forTimeInterval: 6)
        FixtureHarness.capture("tile-4-resting", in: self)
        app.terminate()
    }

    /// Home's banner Details out and back, caught at several points of the way back, so a
    /// snap or a jump on the return shows up frame by frame.
    func testCaptureHeroDetailsRoundTrip() {
        let app = FixtureHarness.launch("app-home")
        Thread.sleep(forTimeInterval: 1.0)
        // From the tab bar down to the banner's Play, then across to Details.
        FixtureHarness.press(.down)
        FixtureHarness.press(.right)
        Thread.sleep(forTimeInterval: 0.8)
        FixtureHarness.capture("hero-0-details-focused", in: self)
        XCUIRemote.shared.press(.select)
        Thread.sleep(forTimeInterval: 4.0)
        FixtureHarness.capture("hero-1-page-open", in: self)
        XCUIRemote.shared.press(.menu)
        for (i, wait) in [0.1, 0.25, 0.25, 0.3, 0.4, 0.6, 1.0, 2.0].enumerated() {
            Thread.sleep(forTimeInterval: wait)
            FixtureHarness.capture("hero-\(i + 2)-closing", in: self)
        }
        app.terminate()
    }

    /// A game's page out of its card and back, caught at several points of the way back: the
    /// card's own words should come up through the picture as it lands, not pop on after it.
    func testCaptureCardRoundTrip() {
        let app = FixtureHarness.launch("app-library")
        Thread.sleep(forTimeInterval: 1.0)
        FixtureHarness.press(.down)
        Thread.sleep(forTimeInterval: 0.8)
        FixtureHarness.capture("card-0-focused", in: self)
        XCUIRemote.shared.press(.select)
        Thread.sleep(forTimeInterval: 3.0)
        FixtureHarness.capture("card-1-page-open", in: self)
        XCUIRemote.shared.press(.menu)
        for (i, wait) in [0.05, 0.05, 0.1, 0.1, 0.2, 1.0].enumerated() {
            Thread.sleep(forTimeInterval: wait)
            FixtureHarness.capture("card-\(i + 2)-closing", in: self)
        }
        app.terminate()
    }

    /// Turned around partway, over and over: the page and the screen under it must come to rest
    /// whole, with nothing left dim, small, soft or pushed aside.
    func testCaptureInterruptedMotion() {
        var app = FixtureHarness.launch("app-library")
        Thread.sleep(forTimeInterval: 1.0)
        FixtureHarness.press(.down)
        Thread.sleep(forTimeInterval: 0.8)
        XCUIRemote.shared.press(.select)
        Thread.sleep(forTimeInterval: 0.15)
        FixtureHarness.capture("turn-0-opening", in: self)
        XCUIRemote.shared.press(.menu)
        Thread.sleep(forTimeInterval: 0.1)
        XCUIRemote.shared.press(.select)
        Thread.sleep(forTimeInterval: 2.0)
        FixtureHarness.capture("turn-1-page-after-back-select", in: self)
        for button in [XCUIRemote.Button.down, .up, .down, .up] { XCUIRemote.shared.press(button) }
        Thread.sleep(forTimeInterval: 2.0)
        FixtureHarness.capture("turn-2-page-after-down-up", in: self)
        XCUIRemote.shared.press(.menu)
        Thread.sleep(forTimeInterval: 2.5)
        FixtureHarness.capture("turn-3-library-after", in: self)
        app.terminate()

        app = FixtureHarness.launch("app-settings-stream")
        Thread.sleep(forTimeInterval: 1.0)
        XCUIRemote.shared.press(.select)
        XCUIRemote.shared.press(.menu)
        Thread.sleep(forTimeInterval: 2.0)
        FixtureHarness.capture("turn-4-settings-after-select-back", in: self)
        app.terminate()
    }

    /// Places only a run of presses reaches: the end of a row, and the far end of a long page
    /// and back.
    func testCaptureEdges() {
        var app = FixtureHarness.launch("app-library")
        FixtureHarness.press(.down)
        FixtureHarness.press(.right, times: 6)
        Thread.sleep(forTimeInterval: 1.5)
        FixtureHarness.capture("edge-0-library-row-end", in: self)
        XCUIRemote.shared.press(.down)
        Thread.sleep(forTimeInterval: 0.3)
        FixtureHarness.capture("edge-1-library-next-row-end-opening", in: self)
        Thread.sleep(forTimeInterval: 1.5)
        FixtureHarness.capture("edge-2-library-next-row-end", in: self)
        app.terminate()
        for (name, fixture, rows) in [("about", "app-settings-about", 10), ("playtime", "app-settings-playtime", 8),
                                      ("controllers", "app-settings-controllers", 8)] {
            app = FixtureHarness.launch(fixture)
            // The fixture moves focus into the page a moment after it shows.
            Thread.sleep(forTimeInterval: 2.0)
            FixtureHarness.press(.down, times: rows)
            Thread.sleep(forTimeInterval: 0.8)
            FixtureHarness.capture("edge-3-\(name)-bottom", in: self)
            // Not one press too many: Up from the first row goes to the tab bar.
            FixtureHarness.press(.up, times: rows - 1)
            Thread.sleep(forTimeInterval: 0.8)
            FixtureHarness.capture("edge-4-\(name)-top", in: self)
            app.terminate()
        }
    }

    /// The End Game question with each button focused, for the End button's glass at rest
    /// and focused.
    func testCaptureEndConfirmationFocus() {
        let app = FixtureHarness.launch("confirm-end", ["-openDialog"])
        Thread.sleep(forTimeInterval: 1.2)
        FixtureHarness.capture("end-0-cancel-focused", in: self)
        FixtureHarness.press(.right)
        Thread.sleep(forTimeInterval: 0.6)
        FixtureHarness.capture("end-1-end-focused", in: self)
        app.terminate()
    }

    override func setUp() {
        continueAfterFailure = true
    }

    func testCaptureEveryFixture() {
        for (name, fixture, extra) in Self.captures {
            let app = FixtureHarness.launch(fixture, extra)
            // Let the focus animation finish before the picture.
            Thread.sleep(forTimeInterval: fixture == "confirm-end" ? 1.2 : 0.8)
            FixtureHarness.capture(name, in: self)
            app.terminate()
        }
    }
}
