import XCTest
@testable import Kumori

/// The picture stands back beside the menu, and is untouched again once it has returned.
@MainActor
final class FramedPictureTests: XCTestCase {
    func testThePictureStandsBesideTheMenuAndReturns() async throws {
        let settings = Settings(), app = AppModel(), player = Player(app: app, settings: settings)
        let c = StreamController(player: player, settings: settings, app: app)
        let window = UIWindow(frame: CGRect(x: 0, y: 0, width: 1920, height: 1080))
        window.rootViewController = c
        window.isHidden = false
        defer { window.isHidden = true }
        let picture = try XCTUnwrap(c.view.subviews.first { $0 is PictureView })
        XCTAssertTrue(picture.transform.isIdentity)

        player.framed = true
        try await wait { picture.frame.width < 1000 }
        XCTAssertEqual(picture.frame.minX, 860, accuracy: 1, "clear of the menu, which ends at 800")
        XCTAssertEqual(picture.frame.maxX, 1840, accuracy: 1, "inside the safe area")
        XCTAssertEqual(picture.frame.midY, 540, accuracy: 1)

        player.framed = false
        try await wait { picture.transform.isIdentity && !picture.layer.masksToBounds }
        XCTAssertEqual(picture.layer.cornerRadius, 0)

        // Asked whether to end the game, it stands in the middle, with room under it.
        player.asksEnd = true
        try await wait { picture.frame.width < 1200 }
        XCTAssertEqual(picture.frame.midX, 960, accuracy: 1)
        XCTAssertEqual(picture.frame.maxY, EndSessionUnderPicture.picture.maxY, accuracy: 1)
        player.asksEnd = false
        try await wait { picture.transform.isIdentity && !picture.layer.masksToBounds }
        c.letGo()
    }

    private func wait(until done: () -> Bool) async throws {
        let end = Date().addingTimeInterval(5)
        while !done(), Date() < end { try await Task.sleep(for: .milliseconds(20)) }
        XCTAssertTrue(done())
    }
}
