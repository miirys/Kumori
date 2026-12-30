import XCTest

/// The in-game menu by remote, page by page, with a picture of each.
final class StreamScreensTests: XCTestCase {
    override func setUp() { continueAfterFailure = true }

    /// Read from one look at the screen. Asked for one by one, an element can lose the focus in between.
    private func focused(_ app: XCUIApplication) -> String {
        func last(_ s: XCUIElementSnapshot) -> String? {
            for child in s.children.reversed() { if let found = last(child) { return found } }
            return s.hasFocus && !s.identifier.isEmpty ? s.identifier : nil
        }
        return (try? app.snapshot()).flatMap(last) ?? ""
    }

    private func expect(_ app: XCUIApplication, _ id: String, _ what: String, line: UInt = #line) {
        let end = Date().addingTimeInterval(3)
        repeat {
            if focused(app) == id { return }
            Thread.sleep(forTimeInterval: 0.2)
        } while Date() < end
        XCTFail("\(what): expected \(id), focus is on \(focused(app))", line: line)
    }

    private func value(_ app: XCUIApplication, _ id: String) -> String {
        app.descendants(matching: .any)[id].firstMatch.value as? String ?? ""
    }

    private func picture(_ name: String) {
        Thread.sleep(forTimeInterval: 1)
        FixtureHarness.capture(name, in: self)
    }

    func testEveryPageOfTheMenu() {
        let app = FixtureHarness.launch("app-stream-menu")
        expect(app, "menu-resume", "opens on Resume")
        FixtureHarness.press(.up)
        expect(app, "tab-game", "Up comes to the page's own tab")
        let pages = [("stream", "menu-res-1440"), ("sound", "menu-sound"), ("stats", "menu-stats-off"), ("controls", "menu-deadzone"), ("overlay", "overlay-on")]
        for (i, page) in pages.enumerated() {
            FixtureHarness.press(.right)
            expect(app, "tab-\(page.0)", "Right turns to \(page.0)")
            picture("stream-menu-\(i + 1)-\(page.0)")
            XCUIRemote.shared.press(.select)
            Thread.sleep(forTimeInterval: 0.8)
            let now = focused(app)
            XCTAssertFalse(now.isEmpty || now.hasPrefix("tab-"), "Select on \(page.0) goes into the page, focus is on \(now)")
            for _ in 0..<12 where !focused(app).hasPrefix("tab-") { FixtureHarness.press(.up) }
            expect(app, "tab-\(page.0)", "Up through \(page.0) comes back to its tab")
        }
        for page in ["controls", "stats", "sound", "stream", "game"] {
            FixtureHarness.press(.left)
            expect(app, "tab-\(page)", "Left turns back to \(page)")
        }
        app.terminate()
    }

    func testASliderIsMovedAndLeft() {
        let app = FixtureHarness.launch("app-stream-menu")
        expect(app, "menu-resume", "opens on Resume")
        FixtureHarness.press(.up)
        for _ in 0..<4 { FixtureHarness.press(.right) }
        expect(app, "tab-controls", "the Controls page")
        XCUIRemote.shared.press(.select)
        expect(app, "menu-deadzone", "Select goes to its first slider")
        let before = value(app, "menu-deadzone")
        FixtureHarness.press(.right)
        expect(app, "menu-deadzone", "Right stays on the slider")
        XCTAssertNotEqual(value(app, "menu-deadzone"), before, "Right moves it")
        FixtureHarness.press(.left)
        XCTAssertEqual(value(app, "menu-deadzone"), before, "Left moves it back")
        FixtureHarness.press(.down)
        expect(app, "menu-mouse", "Down goes on by one")
        picture("stream-menu-slider")
        FixtureHarness.press(.up)
        expect(app, "menu-deadzone", "Up goes back by one")
        app.terminate()
    }

    func testEndGameAsksFirst() {
        let app = FixtureHarness.launch("app-stream-menu")
        expect(app, "menu-resume", "opens on Resume")
        for _ in 0..<4 { FixtureHarness.press(.down) }
        FixtureHarness.press(.right)
        expect(app, "menu-end", "End Game")
        picture("stream-menu-end")
        XCUIRemote.shared.press(.select)
        expect(app, "confirm-cancel", "it asks, with Keep Playing first")
        Thread.sleep(forTimeInterval: 1)
        picture("stream-end-game")
        // Under the picture, which ends at 774, beside each other and on the screen.
        let stay = app.buttons["confirm-cancel"].frame, end = app.buttons["confirm-end"].frame
        let asks = app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH 'End ' AND label ENDSWITH '?'")).firstMatch.frame
        for (what, r) in [("the question", asks), ("Keep Playing", stay), ("End Game", end)] {
            XCTAssertGreaterThan(r.height, 20, what)
            XCTAssertGreaterThan(r.minY, 780, "\(what) is clear of the picture: \(r)")
            XCTAssertLessThan(r.maxY, 1060, "\(what) is on the screen: \(r)")
        }
        XCTAssertLessThan(asks.maxX, stay.minX, "the words end before the buttons")
        XCTAssertLessThan(stay.maxX, end.minX, "the buttons stand apart")
        XCTAssertLessThan(end.maxX, 1600, "\(end)")
        FixtureHarness.press(.right)
        expect(app, "confirm-end", "Right goes to End Game")
        picture("stream-end-game-focused")
        XCUIRemote.shared.press(.menu)
        expect(app, "menu-end", "Back returns to End Game")
        XCUIRemote.shared.press(.select)
        expect(app, "confirm-cancel", "it asks again")
        XCUIRemote.shared.press(.select)
        let menu = app.buttons["menu-end"], until = Date().addingTimeInterval(4)
        while menu.exists, Date() < until { Thread.sleep(forTimeInterval: 0.2) }
        XCTAssertFalse(menu.exists, "Keep Playing goes back to the game, without the menu")
        XCTAssertFalse(app.buttons["confirm-cancel"].exists, "and the question is gone")
        app.terminate()
    }

    func testAChangedModeWaitsForItsButton() {
        let app = FixtureHarness.launch("app-stream-menu")
        expect(app, "menu-resume", "opens on Resume")
        FixtureHarness.press(.up)
        FixtureHarness.press(.right)
        XCUIRemote.shared.press(.select)
        expect(app, "menu-res-1440", "Select goes to the resolution in use")
        FixtureHarness.press(.left)
        XCUIRemote.shared.press(.select)
        XCTAssertTrue(app.buttons["menu-apply-mode"].waitForExistence(timeout: 3), "the button that switches comes up")
        picture("stream-menu-switch")
        app.terminate()
    }

    func testFiltersAndProfiles() {
        let app = FixtureHarness.launch("app-stream-menu-filters")
        expect(app, "menu-resume", "opens on Resume")
        FixtureHarness.press(.up)
        for _ in 0..<5 { FixtureHarness.press(.right) }
        expect(app, "tab-overlay", "the Overlay page")
        XCUIRemote.shared.press(.select)
        expect(app, "overlay-on", "Select goes into it")
        for _ in 0..<3 { FixtureHarness.press(.down) }
        expect(app, "filter-details", "the first filter")
        XCUIRemote.shared.press(.select)
        FixtureHarness.press(.down)
        expect(app, "slider-details-sharpen", "its first slider comes out under it")
        let before = value(app, "slider-details-sharpen")
        for _ in 0..<3 { FixtureHarness.press(.right) }
        XCTAssertNotEqual(value(app, "slider-details-sharpen"), before, "Right moves it")
        picture("stream-overlay-sliders")
        for _ in 0..<12 where focused(app) != "overlay-profile" { FixtureHarness.press(.up) }
        expect(app, "overlay-profile", "back up to the profile")
        XCUIRemote.shared.press(.select)
        expect(app, "profile-0", "the profiles, on the one in use")
        picture("stream-overlay-profiles")
        for _ in 0..<12 where focused(app) != "profile-export" { FixtureHarness.press(.down) }
        XCUIRemote.shared.press(.select)
        expect(app, "copy-done", "the profile as text")
        picture("stream-overlay-export")
        XCUIRemote.shared.press(.menu)
        expect(app, "overlay-profile", "Back goes one step back")
        XCTAssertTrue(app.descendants(matching: .any)["stream-menu"].exists, "and leaves the menu open")
        app.terminate()
    }

    func testCaptureTroubleAndLargeText() {
        for (name, fixture, args) in [("stream-live-trouble", "app-stream-live-trouble", []),
                                      ("stream-menu-filters-large-text", "app-stream-menu-filters", ["-typeSize", "ax3"])] as [(String, String, [String])] {
            let app = FixtureHarness.launch(fixture, args)
            if fixture.hasSuffix("filters") {
                FixtureHarness.press(.up)
                for _ in 0..<5 { FixtureHarness.press(.right) }
            }
            picture(name)
            app.terminate()
        }
    }
}
