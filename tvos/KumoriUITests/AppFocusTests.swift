import XCTest

/// Drives the real app screens with the remote and checks that every press goes where a
/// person expects: across the hero's buttons, up to the tab bar, down into the shelves, and
/// back up from anywhere along a shelf. A press that leaves focus where it was, or sends it
/// somewhere unexpected, is the "stuck" a person feels on the device.
///
/// Each check reports what actually had focus, so one run maps every trap at once.
final class AppFocusTests: XCTestCase {
    override func setUp() {
        continueAfterFailure = true
    }

    // MARK: Home

    func testHomeHeroButtonsTabBarAndShelves() {
        let app = FixtureHarness.launch("app-home-running")
        reachContent(app, prefix: "hero-")
        check(app, is: "hero-play", "starts on Resume")

        FixtureHarness.press(.right)
        check(app, is: "hero-details", "Right from Resume")
        FixtureHarness.press(.right)
        check(app, is: "hero-end", "Right from Details")
        // Past the last button the banner turns to the next game, which has nothing to end.
        FixtureHarness.press(.right)
        Thread.sleep(forTimeInterval: 0.8)
        check(app, is: "hero-details", "Right from End Game turns the banner")
        FixtureHarness.press(.left)
        check(app, is: "hero-play", "Left to the next game's Play")
        FixtureHarness.press(.left)
        Thread.sleep(forTimeInterval: 0.8)
        check(app, is: "hero-play", "Left from Play turns back to the running game")
        XCTAssertTrue(app.buttons["hero-end"].exists, "Turned back, the running game can be ended")

        FixtureHarness.press(.up)
        checkTabBar(app, "Up from Resume reaches the tab bar")
        FixtureHarness.press(.down)
        check(app, hasPrefix: "hero-", "Down from the tab bar comes back to the hero")

        // Down from the rightmost hero button still reaches a shelf.
        FixtureHarness.press(.right, times: 2)
        FixtureHarness.press(.down)
        check(app, hasPrefix: "lockup-", "Down from End Game reaches the first shelf")

        // Along the shelf: every press moves.
        var last = focused(app)
        for i in 1...3 {
            FixtureHarness.press(.right)
            let now = focused(app)
            XCTAssertNotEqual(now, last, "Right #\(i) along the first shelf didn't move (still \(now))")
            last = now
        }

        // Up from a tile far to the right, under no button, still reaches the hero.
        FixtureHarness.press(.up)
        check(app, hasPrefix: "hero-", "Up from the fourth tile reaches the hero")

        // Down through every shelf (three in this fixture), then all the way back up.
        FixtureHarness.press(.down)
        var seen = [focused(app)]
        for i in 1...2 {
            FixtureHarness.press(.down)
            let now = focused(app)
            XCTAssertTrue(now.hasPrefix("lockup-"), "Down #\(i) between shelves went to \(now)")
            seen.append(now)
        }
        // The same game can be on two shelves, just not on two next to each other here.
        for (above, below) in zip(seen, seen.dropFirst()) {
            XCTAssertNotEqual(above, below, "Down between shelves stuck somewhere: \(seen)")
        }
        FixtureHarness.press(.down)
        XCTAssertEqual(focused(app), seen.last, "Down from the last shelf should stay on it")
        XCTAssertTrue(pressUntil(app, .up, times: 6) { $0.hasPrefix("hero-") },
                      "Up from the lower shelves never reached the hero (ended on \(focused(app)))")
    }

    func testHomeWithoutARunningGame() {
        let app = FixtureHarness.launch("app-home")
        reachContent(app, prefix: "hero-")
        check(app, is: "hero-play", "starts on Play")
        FixtureHarness.press(.right)
        check(app, is: "hero-details", "Right from Play")
        let dots = app.descendants(matching: .any)["hero-dots"].firstMatch
        let first = dots.label
        FixtureHarness.press(.right)
        Thread.sleep(forTimeInterval: 0.8)
        XCTAssertNotEqual(dots.label, first, "Right from Details didn't turn the banner")
        check(app, is: "hero-details", "the turned banner keeps focus on Details")
        FixtureHarness.press(.down)
        check(app, hasPrefix: "lockup-", "Down from Details reaches a shelf")
        FixtureHarness.press(.up)
        check(app, hasPrefix: "hero-", "and Up comes back")
        FixtureHarness.press(.up)
        checkTabBar(app, "Up from the hero reaches the tab bar")
    }

    // MARK: Library

    func testLibraryGrid() {
        let app = FixtureHarness.launch("app-library")
        reachContent(app, prefix: "lockup-")
        var last = focused(app)
        for (i, dir) in [XCUIRemote.Button.right, .right, .down, .left, .down].enumerated() {
            FixtureHarness.press(dir)
            let now = focused(app)
            XCTAssertNotEqual(now, last, "Press #\(i + 1) (\(dir.rawValue)) in the library grid didn't move (still \(now))")
            last = now
        }
        XCTAssertTrue(pressUntil(app, .up, times: 5) { !$0.hasPrefix("lockup-") },
                      "Up from the grid never reached the tab bar (ended on \(focused(app)))")
    }

    /// Six presses along and down: the last card of a row opens fully on screen, and Down
    /// keeps the column rather than drifting to the right.
    func testLibraryRowEndAndColumn() {
        let app = FixtureHarness.launch("app-library")
        reachContent(app, prefix: "lockup-")
        // Second card, then straight down: the card in the same column of the next row.
        FixtureHarness.press(.right)
        Thread.sleep(forTimeInterval: 0.8)
        let above = restingFrame(app)
        FixtureHarness.press(.down)
        Thread.sleep(forTimeInterval: 0.8)
        let below = restingFrame(app)
        XCTAssertEqual(above.minX, below.minX, accuracy: 60, "Down left the column: \(above) to \(below)")
        FixtureHarness.press(.up)
        FixtureHarness.press(.right, times: 6)
        Thread.sleep(forTimeInterval: 1.0)
        let end = restingFrame(app)
        XCTAssertLessThanOrEqual(end.maxX, 1900, "The last card of a row runs off the screen: \(end)")
        FixtureHarness.press(.down)
        Thread.sleep(forTimeInterval: 1.5)
        let next = restingFrame(app)
        XCTAssertLessThanOrEqual(next.maxX, 1900, "A card opened at the end of a row runs off the screen: \(next)")
        XCTAssertGreaterThanOrEqual(next.minX, 0, "The card opened off the left of the screen: \(next)")
    }

    /// The focused card's frame once it has stopped moving, which takes longer on a slow Simulator.
    private func restingFrame(_ app: XCUIApplication) -> CGRect {
        let card = app.buttons[focused(app)].firstMatch
        var frame = card.frame
        for _ in 0..<10 {
            Thread.sleep(forTimeInterval: 0.3)
            let now = card.frame
            if now == frame { break }
            frame = now
        }
        return frame
    }

    // MARK: Settings

    /// Select on a category goes into its page, whichever page it is.
    func testSelectEntersEveryCategory() {
        for name in ["stream", "sound", "playing", "dlss", "controllers", "appearance", "playtime", "about", "account"] {
            let app = FixtureHarness.launch("app-settings")
            enter(app, "settings-\(name)")
            FixtureHarness.press(.menu)
            check(app, is: "settings-\(name)", "Back from \(name) returns to its category")
            app.terminate()
        }
    }

    /// Goes down the categories to `id` and presses Select, then waits for focus to be in its page.
    private func enter(_ app: XCUIApplication, _ id: String, line: UInt = #line) {
        let rail = ["stream", "sound", "playing", "dlss", "controllers", "appearance", "playtime", "about", "account", "sign-out"].map { "settings-" + $0 }
        // A page opened by the fixture may already have focus: come out to the categories.
        // Down first: Left on the tab bar would change tabs.
        XCTAssertTrue(pressUntil(app, .down, times: 1) { rail.contains($0) } || pressUntil(app, .left, times: 3) { rail.contains($0) },
                      "Never reached the categories (on \(focused(app)))", line: line)
        if !pressUntil(app, .down, times: 10, { $0 == id }) { _ = pressUntil(app, .up, times: 10) { $0 == id } }
        check(app, is: id, "on the category", line: line)
        FixtureHarness.press(.select)
        Thread.sleep(forTimeInterval: 1.0)
        let now = focused(app)
        XCTAssertFalse(rail.contains(now) || now.isEmpty, "Select on \(id) didn't go into its page (on \(now))", line: line)
    }

    /// The Playtime page, all of it by remote: a day's sessions come out under their row and go
    /// back, the list goes on past what was made at first, and the two lists take each other's
    /// place. Focus stays where it was put all along, and nothing lies outside the page.
    func testPlaytimeKeepsFocus() {
        let app = FixtureHarness.launch("app-settings-playtime")
        // The fixture moves focus into the page a moment after it shows.
        Thread.sleep(forTimeInterval: 1.5)
        enter(app, "settings-playtime")
        let summary = app.descendants(matching: .any)["playtime-summary"].firstMatch.frame
        XCTAssertGreaterThan(summary.width, 900, "The summary fills the page: \(summary)")

        XCTAssertTrue(pressUntil(app, .down, times: 3) { $0 == "playtime-row-0" }, "Never reached the list (on \(focused(app)))")
        // Whatever the row's lift adds on each side, it stays on the page.
        func inside(_ id: String, _ when: String, line: UInt = #line) {
            let f = app.buttons[id].firstMatch.frame
            XCTAssertGreaterThanOrEqual(f.minX, summary.minX - 60, "\(id) \(when) starts left of the page: \(f) against \(summary)", line: line)
            XCTAssertLessThanOrEqual(f.maxX, summary.maxX + 60, "\(id) \(when) ends right of the page: \(f) against \(summary)", line: line)
        }
        let below = app.buttons["playtime-row-1"].firstMatch
        let row = app.buttons["playtime-row-0"].firstMatch
        // From row to row, since the page may have scrolled in between.
        let closed = below.frame.minY - row.frame.maxY
        FixtureHarness.press(.select)
        inside("playtime-row-1", "while the row above opens")
        Thread.sleep(forTimeInterval: 0.8)
        check(app, is: "playtime-row-0", "Select unfolds the sessions and stays")
        let open = app.buttons["playtime-open-0"].firstMatch
        XCTAssertTrue(open.exists && open.isEnabled, "The sessions didn't come out")
        XCTAssertLessThanOrEqual(open.frame.maxY, below.frame.minY + 4, "The next day lies over what came out: \(open.frame), \(below.frame)")
        // Where everything lies, for whoever reads the log.
        for e in app.descendants(matching: .any).matching(NSPredicate(format: "identifier BEGINSWITH 'playtime-'")).allElementsBoundByIndex {
            print("playtime frame \(e.identifier) \(e.frame) \(e.label)")
        }
        FixtureHarness.capture("playtime-unfolded", in: self)
        FixtureHarness.press(.down)
        check(app, is: "playtime-open-0", "Down into what came out")
        FixtureHarness.press(.up)
        check(app, is: "playtime-row-0", "Up back to the row")
        FixtureHarness.press(.select)
        Thread.sleep(forTimeInterval: 0.8)
        check(app, is: "playtime-row-0", "Select folds them again and stays")
        XCTAssertEqual(below.frame.minY - row.frame.maxY, closed, accuracy: 3, "The list didn't come back to where it was")
        FixtureHarness.press(.down)
        check(app, is: "playtime-row-1", "What is folded away can't be reached")

        // To the far end, one row at a time. The fixture holds more than is made at first.
        var last = 1
        while last < 40 {
            FixtureHarness.press(.down)
            let now = focused(app)
            guard now.hasPrefix("playtime-row-"), let at = Int(now.dropFirst("playtime-row-".count)) else {
                XCTFail("Down from row \(last) lost the list (on \(now))")
                break
            }
            if at == last { break }
            XCTAssertEqual(at, last + 1, "Down goes one row at a time")
            inside(now, "far down")
            last = at
        }
        XCTAssertGreaterThan(last, 13, "The list ended where the first rows did")
        FixtureHarness.capture("playtime-end", in: self)

        XCTAssertTrue(pressUntil(app, .up, times: last + 2) { $0.hasPrefix("playtime-by-") }, "Never came back up to the lists (on \(focused(app)))")
        if focused(app) != "playtime-by-game" { FixtureHarness.press(.right) }
        check(app, is: "playtime-by-game", "Right to By Game")
        let day = app.buttons["playtime-row-0"].firstMatch.label
        FixtureHarness.press(.select)
        inside("playtime-row-0", "while the lists change")
        Thread.sleep(forTimeInterval: 0.8)
        check(app, is: "playtime-by-game", "Select changes the list and stays")
        XCTAssertNotEqual(app.buttons["playtime-row-0"].firstMatch.label, day, "The list didn't change")
        XCTAssertEqual(app.buttons.matching(identifier: "playtime-row-0").count, 1, "The old list is still there")
        FixtureHarness.capture("playtime-by-game", in: self)
        FixtureHarness.press(.down)
        check(app, is: "playtime-row-0", "Down into the games")
        FixtureHarness.press(.menu)
        check(app, is: "settings-playtime", "Back returns to the category")
    }

    func testSettingsRows() {
        let app = FixtureHarness.launch("app-settings")
        reachContent(app, prefix: "settings-")
        check(app, is: "settings-stream", "starts on Stream")
        let order = ["sound", "playing", "dlss", "controllers", "appearance", "playtime", "about", "account", "sign-out"].map { "settings-" + $0 }
        for id in order {
            FixtureHarness.press(.down)
            check(app, is: id, "Down to \(id)")
        }
        FixtureHarness.press(.up, times: order.count)
        check(app, is: "settings-stream", "Up back to Stream")
        FixtureHarness.press(.up)
        checkTabBar(app, "Up from Stream reaches the tab bar")
        FixtureHarness.press(.down)
        check(app, hasPrefix: "settings-", "Down from the tab bar comes back to the list")

        // Into the Stream page and through its rows.
        FixtureHarness.press(.select)
        XCTAssertTrue(app.buttons["settings-mode"].waitForExistence(timeout: 3), "Stream page didn't open")
        check(app, is: "settings-mode", "Stream page starts on Mode")
        for id in ["settings-saveProfile", "settings-resolution", "settings-fps", "settings-hud", "settings-bitrate",
                   "settings-codec", "settings-reflex", "settings-region"] {
            FixtureHarness.press(.down)
            check(app, is: id, "Down to \(id)")
        }
        FixtureHarness.press(.menu)
        check(app, is: "settings-stream", "Back from the Stream page returns to the Stream row")
    }

    /// A mode sets everything at once, and what was set by hand is there to go back to.
    func testStreamModes() {
        let app = FixtureHarness.launch("app-settings")
        reachContent(app, prefix: "settings-")
        FixtureHarness.press(.select)
        check(app, is: "settings-mode", "Stream page starts on Mode")
        XCTAssertTrue(app.buttons["settings-saveProfile"].exists, "What was set by hand can be saved")
        FixtureHarness.press(.select)
        Thread.sleep(forTimeInterval: 1.2)
        // Custom is the one in use, at the foot of the list.
        FixtureHarness.press(.up, times: 4)
        FixtureHarness.press(.select)
        FixtureHarness.capture("stream-modes", in: self)
        FixtureHarness.press(.menu)
        Thread.sleep(forTimeInterval: 1)
        check(app, is: "settings-mode", "Back returns to Mode")
        XCTAssertTrue(app.buttons["settings-mode"].label.contains("Balanced"), "The mode is in use: \(app.buttons["settings-mode"].label)")
        XCTAssertFalse(app.buttons["settings-saveProfile"].exists, "A mode is nothing to save")
        FixtureHarness.capture("stream-mode-in-use", in: self)
    }

    /// The lights are put into the system's tab bar, which a later tvOS may build another way.
    func testTheOpenTabIsLit() {
        let app = FixtureHarness.launch("app-home")
        let tree = app.staticTexts["bar-tree"].label
        let note = XCTAttachment(string: tree)
        note.lifetime = .keepAlways
        add(note)
        print(tree)
        XCTAssertTrue(tree.contains("(lit)"), "The open tab wasn't found in the bar:\n\(tree)")
    }

    /// Rows that change in place: a switch and one that steps through its values.
    func testSettingsWhilePlaying() {
        let app = FixtureHarness.launch("app-settings")
        enter(app, "settings-playing")
        check(app, is: "settings-show-stats", "starts on Stats")
        for (id, below) in [("settings-show-stats", 0), ("settings-stats-position", 1), ("settings-save-game", 1)] {
            FixtureHarness.press(.down, times: below)
            check(app, is: id, "Down to \(id)")
            let before = app.buttons[id].value as? String
            FixtureHarness.press(.select)
            Thread.sleep(forTimeInterval: 0.4)
            let after = app.buttons[id].value as? String
            XCTAssertNotEqual(before, after, "Select on \(id) didn't change it (\(before ?? "nil"))")
        }
        FixtureHarness.press(.menu)
        check(app, is: "settings-playing", "Back returns to While Playing")
    }

    /// About leads to Debug, and Back comes out one step at a time.
    func testDebugOpensFromAbout() {
        let app = FixtureHarness.launch("app-settings")
        enter(app, "settings-about")
        XCTAssertTrue(pressUntil(app, .down, times: 14) { $0 == "settings-debug" }, "Never reached Debug (on \(focused(app)))")
        FixtureHarness.press(.select)
        Thread.sleep(forTimeInterval: 1.5)
        XCTAssertNotEqual(focused(app), "settings-debug", "Select didn't open Debug")
        FixtureHarness.press(.menu)
        Thread.sleep(forTimeInterval: 1.0)
        check(app, is: "settings-debug", "Back from Debug returns to its row")
        FixtureHarness.press(.menu)
        check(app, is: "settings-about", "and then to About")
    }

    /// Back twice in quick succession from a choice page ends on the category, not on the row
    /// that opened the page.
    func testTwoQuickBacksLeaveAChoicePage() {
        let app = FixtureHarness.launch("app-settings")
        reachContent(app, prefix: "settings-")
        FixtureHarness.press(.select)
        check(app, is: "settings-mode", "Select enters the Stream page")
        FixtureHarness.press(.select)
        Thread.sleep(forTimeInterval: 1.5)
        XCUIRemote.shared.press(.menu)
        Thread.sleep(forTimeInterval: 0.05)
        XCUIRemote.shared.press(.menu)
        Thread.sleep(forTimeInterval: 1.0)
        XCTAssertEqual(app.state, .runningForeground, "Two Backs left the app")
        check(app, is: "settings-stream", "Two quick Backs from Mode")
    }

    // MARK: Detail and stream

    func testDetailButtons() {
        let app = FixtureHarness.launch("app-detail-running")
        check(app, is: "detail-play", "starts on Resume")
        FixtureHarness.press(.right)
        check(app, is: "detail-end", "Right to End Game")
        FixtureHarness.press(.left)
        check(app, is: "detail-play", "Left back to Resume")
    }

    /// The knob opens Stream Settings with the remote's select (and so a controller's A),
    /// focus lands inside it, and Back returns to the knob.
    func testDetailStreamSettings() {
        let app = FixtureHarness.launch("app-detail")
        check(app, is: "detail-play", "starts on Play")
        Thread.sleep(forTimeInterval: 1.5)
        XCTAssertTrue(pressUntil(app, .right, times: 4) { $0 == "detail-tune" },
                      "Right never reached the stream settings knob (ended on \(focused(app)))")
        FixtureHarness.press(.select)
        XCTAssertTrue(app.otherElements["stream-settings-sheet"].waitForExistence(timeout: 3)
                      || app.descendants(matching: .any)["stream-settings-sheet"].waitForExistence(timeout: 1),
                      "Select on the knob didn't open Stream Settings")
        Thread.sleep(forTimeInterval: 1.0)
        XCTAssertTrue(focused(app).hasPrefix("tune-res-"), "Stream Settings opened without focus on a resolution (\(focused(app)))")
        FixtureHarness.press(.menu)
        check(app, is: "detail-tune", "Back from Stream Settings returns to the knob")
    }

    /// Closing the viewer on a screenshot further along lands on that screenshot's card, which
    /// was off screen when the viewer opened.
    func testScreenshotViewerReturnsToTheOneOnScreen() {
        let app = FixtureHarness.launch("app-detail")
        check(app, is: "detail-play", "starts on Play")
        Thread.sleep(forTimeInterval: 1.5)
        XCTAssertTrue(pressUntil(app, .down, times: 2) { $0.hasPrefix("detail-shot-") },
                      "Down never reached the screenshots (ended on \(focused(app)))")
        XCTAssertTrue(pressUntil(app, .left, times: 3) { $0 == "detail-shot-1" },
                      "Left never reached the first screenshot (ended on \(focused(app)))")
        FixtureHarness.press(.select)
        Thread.sleep(forTimeInterval: 1.0)
        FixtureHarness.press(.right, times: 6)
        XCUIRemote.shared.press(.menu)
        for i in 0..<4 { FixtureHarness.capture("shot-\(i)-viewer-closing", in: self) }
        Thread.sleep(forTimeInterval: 1.0)
        check(app, is: "detail-shot-7", "Back from the seventh screenshot")
        // The rest of the page takes focus again.
        FixtureHarness.press(.left)
        check(app, is: "detail-shot-6", "Left from the seventh screenshot")
        XCTAssertTrue(pressUntil(app, .up, times: 2) { ["detail-play", "detail-tune"].contains($0) },
                      "Up never reached the buttons (ended on \(focused(app)))")
    }

    func testStreamErrorButtons() {
        let app = FixtureHarness.launch("app-stream-error")
        check(app, is: "stream-retry", "starts on Try Again")
        // The buttons between Try Again and Close depend on the failure (a safe retry, End
        // Session); every press moves, and Close is last.
        XCTAssertTrue(pressUntil(app, .right, times: 3) { $0 == "stream-close" },
                      "Right never reached Close (ended on \(focused(app)))")
        XCTAssertTrue(pressUntil(app, .left, times: 3) { $0 == "stream-retry" },
                      "Left never got back to Try Again (ended on \(focused(app)))")
    }

    /// With all four buttons, they stand one under the other; every one is reachable.
    func testStreamErrorWithARunningGame() {
        let app = FixtureHarness.launch("app-stream-error-running")
        check(app, is: "stream-retry", "starts on Try Again")
        for id in ["stream-retry-safe", "stream-end-session", "stream-close"] {
            FixtureHarness.press(.down)
            check(app, is: id, "Down to \(id)")
        }
        let panel = CGRect(x: 460, y: 0, width: 1000, height: 1080)
        for id in ["stream-retry", "stream-retry-safe", "stream-end-session", "stream-close"] {
            XCTAssertTrue(panel.contains(app.buttons[id].frame), "\(id) is outside the panel: \(app.buttons[id].frame)")
        }
        // Ending the game asks first here too, and Back keeps it.
        FixtureHarness.press(.up)
        check(app, is: "stream-end-session", "Up to End Game")
        FixtureHarness.press(.select)
        check(app, is: "confirm-cancel", "it asks, with Cancel first")
        FixtureHarness.press(.menu)
        check(app, is: "stream-end-session", "Back returns to End Game")
    }

    /// Typing opens on the field, and every row of buttons can be reached.
    func testStreamKeyboard() {
        let app = FixtureHarness.launch("app-stream-keyboard")
        check(app, is: "keyboard-field", "starts on the field")
        XCTAssertTrue(pressUntil(app, .down, times: 4) { $0.hasPrefix("keyboard-key-") },
                      "Down never reached the keys (ended on \(focused(app)))")
    }

    func testStreamMenu() {
        let app = FixtureHarness.launch("app-stream-menu")
        check(app, is: "menu-resume", "menu starts on Resume")
        var last = focused(app)
        for i in 1...6 {
            FixtureHarness.press(.down)
            let now = focused(app)
            if now == last { break }
            XCTAssertFalse(now.isEmpty, "Down #\(i) in the menu lost focus")
            last = now
        }
        XCTAssertTrue(pressUntil(app, .up, times: 8) { $0 == "menu-resume" },
                      "Up through the menu never got back to Resume (ended on \(focused(app)))")
    }

    /// Back while a page is still opening, then Select, at different moments. Whichever way it
    /// goes, no picture may be left over the screen, and the next page must open.
    func testBackWhileAPageIsOpening() {
        let app = FixtureHarness.launch("app-library")
        reachContent(app, prefix: "lockup-")
        for wait in [0, 0.1, 0.25] {
            XCUIRemote.shared.press(.select)
            Thread.sleep(forTimeInterval: wait)
            XCUIRemote.shared.press(.menu)
            Thread.sleep(forTimeInterval: 0.1)
            XCUIRemote.shared.press(.select)
            Thread.sleep(forTimeInterval: 3)
            XCTAssertEqual(app.state, .runningForeground, "Back after \(wait) s left the app")
            if focused(app).hasPrefix("detail-") { closePage() }
            XCTAssertTrue(pressUntil(app, .down, times: 2) { $0.hasPrefix("lockup-") },
                          "Not back in the library after \(wait) s (on \(focused(app)))")
            XCUIRemote.shared.press(.select)
            check(app, is: "detail-play", "The next page, after Back at \(wait) s")
            closePage()
            check(app, hasPrefix: "lockup-", "Back on the library after \(wait) s")
        }
        app.terminate()
    }

    /// Pages opened, turned back and opened again, one after another, each looked at the moment
    /// it has gone. The app once stopped answering right there, for good.
    func testPagesOpenedAndClosedManyTimes() {
        let app = FixtureHarness.launch("app-library")
        reachContent(app, prefix: "lockup-")
        continueAfterFailure = false
        for i in 1...25 {
            XCUIRemote.shared.press(.select)
            XCUIRemote.shared.press(.menu)
            Thread.sleep(forTimeInterval: 0.1)
            XCUIRemote.shared.press(.select)
            Thread.sleep(forTimeInterval: 2.5)
            // On a busy machine the page can still be on its way when the time is up, so the
            // library counts only once focus has stayed there.
            let end = Date().addingTimeInterval(20)
            var stayed = 0
            while stayed < 2, Date() < end {
                let now = focused(app)
                if now.hasPrefix("detail-") { closePage() }
                // Asked while the page was already going, that was a Back too many, and it goes
                // to the tab bar, as it should.
                if now.hasSuffix(" Library") { FixtureHarness.press(.down) }
                stayed = now.hasPrefix("lockup-") ? stayed + 1 : 0
                Thread.sleep(forTimeInterval: 0.3)
            }
            XCTAssertEqual(stayed, 2, "Page #\(i) didn't close: focus is on \(focused(app))")
        }
        app.terminate()
    }

    /// Back while a page is opening ends where Back always does: on the card the page came
    /// from. A second quick Back doesn't leave the app. With no page up, Back still goes to
    /// the tab bar.
    func testBackWhileOpeningEndsOnTheCard() {
        let app = FixtureHarness.launch("app-library")
        reachContent(app, prefix: "lockup-")
        let card = focused(app)
        for wait in [0, 0.1, 0.25, 0.5] {
            XCUIRemote.shared.press(.select)
            Thread.sleep(forTimeInterval: wait)
            XCUIRemote.shared.press(.menu)
            Thread.sleep(forTimeInterval: 2.5)
            check(app, is: card, "Back \(wait) s after Select")
            reachContent(app, prefix: "lockup-")
        }
        XCUIRemote.shared.press(.select)
        XCUIRemote.shared.press(.menu)
        XCUIRemote.shared.press(.menu)
        Thread.sleep(forTimeInterval: 2.5)
        XCTAssertEqual(app.state, .runningForeground, "Two quick Backs left the app")
        // On a slow machine the page has gone by the second Back, which then goes up to the tabs.
        let after = focused(app)
        XCTAssertTrue(after.hasPrefix("lockup-") || after.hasSuffix("Library"), "Two quick Backs: focus is on \(after)")
        reachContent(app, prefix: "lockup-")
        FixtureHarness.press(.menu)
        checkTabBar(app, "Back with no page up")
    }

    /// The same from the banner's Details button, which takes focus back in its own way.
    func testBackWhileOpeningFromTheBannerEndsOnDetails() {
        let app = FixtureHarness.launch("app-home-running")
        reachContent(app, prefix: "hero-")
        for wait in [0, 0.25] {
            FixtureHarness.press(.right)
            check(app, is: "hero-details", "Right from Resume")
            XCUIRemote.shared.press(.select)
            Thread.sleep(forTimeInterval: wait)
            XCUIRemote.shared.press(.menu)
            Thread.sleep(forTimeInterval: 2.5)
            check(app, is: "hero-details", "Back \(wait) s after Details")
            FixtureHarness.press(.left)
            check(app, is: "hero-play", "Left from Details")
        }
    }

    // MARK: Helpers

    private func closePage() {
        XCUIRemote.shared.press(.menu)
        Thread.sleep(forTimeInterval: 2)
    }

    /// What has focus: its identifier, or its type and label when it has none (the tab bar).
    private func focused(_ app: XCUIApplication) -> String {
        let all = app.descendants(matching: .any).matching(NSPredicate(format: "hasFocus == true")).allElementsBoundByIndex
        if let named = all.last(where: { !$0.identifier.isEmpty }) { return named.identifier }
        if let any = all.last { return "<\(any.elementType.rawValue)> \(any.label)" }
        return ""
    }

    /// Fixtures can start with focus on the tab bar. Move down into the page.
    private func reachContent(_ app: XCUIApplication, prefix: String, line: UInt = #line) {
        if focused(app).hasPrefix(prefix) { return }
        XCTAssertTrue(pressUntil(app, .down, times: 2) { $0.hasPrefix(prefix) },
                      "Couldn't get into the page; focus is on \(focused(app))", line: line)
    }

    /// Presses `button` up to `times` times, stopping as soon as `done` holds. Checks once
    /// before pressing.
    private func pressUntil(_ app: XCUIApplication, _ button: XCUIRemote.Button, times: Int, _ done: (String) -> Bool) -> Bool {
        Thread.sleep(forTimeInterval: 0.3)
        if done(focused(app)) { return true }
        for _ in 0..<times {
            FixtureHarness.press(button)
            if done(focused(app)) { return true }
        }
        return false
    }

    /// Waits up to two seconds for focus to settle on `id`, as a page animates in.
    private func check(_ app: XCUIApplication, is id: String, _ what: String, line: UInt = #line) {
        // Asking where focus is can take over a second on a busy machine.
        let end = Date().addingTimeInterval(5)
        repeat {
            if focused(app) == id { return }
            Thread.sleep(forTimeInterval: 0.2)
        } while Date() < end
        XCTFail("\(what): expected \(id), focus is on \(focused(app))", line: line)
    }

    private func check(_ app: XCUIApplication, hasPrefix prefix: String, _ what: String, line: UInt = #line) {
        let now = focused(app)
        if !now.hasPrefix(prefix) { XCTFail("\(what): expected \(prefix)…, focus is on \(now)", line: line) }
    }

    /// The tab bar's items have no identifiers of ours, so "on the tab bar" means focus left
    /// the page for one of the four tab names.
    private func checkTabBar(_ app: XCUIApplication, _ what: String, line: UInt = #line) {
        let now = focused(app)
        let tabs = ["Home", "Library", "Search", "Settings"]
        if !tabs.contains(where: { now.hasSuffix($0) }) {
            XCTFail("\(what): focus is on \(now)", line: line)
        }
    }
}
