import SwiftUI
import XCTest
@testable import Kumori

/// The game page's springs, stepped by hand: what happens when a frame is dropped, when the
/// person turns around partway, and at the very end of Back.
final class GamePageMotionTests: XCTestCase {
    private let tile = CGRect(x: 80, y: 620, width: 590, height: 332)
    private var now: CFTimeInterval = 100

    /// Runs `seconds` of frames, checking each one.
    private func run(_ motion: GamePageMotion, _ seconds: Double, frame: Double = 1.0 / 60,
                     check: (GamePageMotion) -> Void = { _ in }) {
        for _ in 0..<Int((seconds / frame).rounded()) {
            now += frame
            motion.advance(at: now)
            check(motion)
        }
    }

    private func opened(source: String = "library|a", sections: [Int] = [3, 3], reduced: Bool = false) -> GamePageMotion {
        let motion = GamePageMotion()
        motion.open(source: source, origin: tile, sections: sections, reduced: reduced)
        run(motion, 2)
        return motion
    }

    func testTheStiffestSpringHoldsThroughLongFrames() {
        var link = MotionSpring(0, 0.018, 0.98)
        link.target = 300
        for _ in 0..<20 {
            link.step(1.0 / 30)
            XCTAssertLessThan(abs(link.x), 301)
        }
        XCTAssertEqual(link.x, 300, accuracy: 0.01)
    }

    func testASpringMovesTheSameHoweverTheTimeIsCut() {
        for damping in [0.7, 0.88, 1.0] as [CGFloat] {
            var whole = MotionSpring(0, 0.6, damping), halves = whole
            whole.target = 1
            halves.target = 1
            for _ in 0..<20 {
                whole.step(1.0 / 30)
                halves.step(1.0 / 60)
                halves.step(1.0 / 60)
                XCTAssertEqual(whole.x, halves.x, accuracy: 0.0001)
            }
        }
    }

    func testWordsStayWithThePageWhenAFrameIsDroppedWhileScrolling() {
        let motion = opened()
        var y: CGFloat = 0
        for i in 0..<60 {
            let frame = i == 30 ? 1.0 / 30 : 1.0 / 60
            y += 900 * CGFloat(frame)
            motion.setScroll(y)
            now += frame
            motion.advance(at: now)
            for piece in ChainPiece.allCases {
                XCTAssertLessThan(abs(motion.scroll - motion.scrollLink(piece).x), 200)
            }
        }
    }

    func testTurningAroundQuicklyLeavesEverySectionWhereFocusIs() {
        let motion = opened()
        motion.setFocusSection(0)
        run(motion, 0.05)
        motion.setFocusSection(-1)
        run(motion, 2)
        XCTAssertEqual(motion.reveal(section: 0, item: 2), 0, accuracy: 0.001)
        motion.setFocusSection(0)
        run(motion, 1.5)
        motion.setFocusSection(-1)
        run(motion, 0.02)
        motion.setFocusSection(0)
        run(motion, 2)
        for item in 0..<3 { XCTAssertEqual(motion.reveal(section: 0, item: item), 1, accuracy: 0.001) }
    }

    func testTheTileIsBackBeforeThePictureGoes() {
        let motion = opened()
        XCTAssertTrue(motion.hidesTile)
        var finished = false
        var last: CGFloat = 1
        motion.close { finished = true }
        run(motion, 2) { m in
            guard m.artVisible else { return }
            last = m.cover
        }
        XCTAssertTrue(finished)
        XCTAssertLessThan(last, 0.02, "the picture was still showing when it was taken away")
        XCTAssertFalse(motion.hidesTile)
    }

    func testTurningBackPartwayNeverJumps() {
        for source in ["library|a", "hero|a"] {
            let motion = opened(source: source)
            motion.close {}
            run(motion, 0.2)
            var art = motion.art.x, cover = motion.cover
            motion.reopen()
            run(motion, 2) { m in
                XCTAssertLessThan(abs(m.art.x - art), 0.12)
                XCTAssertLessThan(abs(m.cover - cover), 0.35)
                art = m.art.x
                cover = m.cover
            }
            XCTAssertEqual(motion.art.x, 1)
            XCTAssertFalse(motion.moving)
        }
    }

    func testReduceMotionOnlyFadesAndIsQuick() {
        let motion = GamePageMotion()
        motion.open(source: "library|a", origin: tile, sections: [3], reduced: true)
        XCTAssertEqual(motion.art.x, 1)
        run(motion, 0.15)
        XCTAssertGreaterThan(motion.presence.x, 0.98)
        var finished = false
        motion.fadeOut(reduced: true) { finished = true }
        run(motion, 0.12) { XCTAssertTrue($0.art.x == 1 || finished) }
        XCTAssertTrue(finished)
    }

    /// As the picture dissolves into its tile, the tile is drawn exactly where the picture is.
    func testTheTileIsDrawnWhereThePictureIsWhileTheyDissolve() {
        // A tile 410 by 231, drawn larger from its middle and up a little, as under focus.
        let box = CGRect(x: 530, y: 620, width: 410, height: 231)
        let w = box.width * TVGameTile.lift, h = box.height * TVGameTile.lift
        let drawn = CGRect(x: box.midX - w / 2, y: box.midY - TVGameTile.rise - h / 2, width: w, height: h)
        let screen = TVTokens.stage
        for g in [0, 0.01, 0.045] as [CGFloat] {
            let ride = TileRide(g: g, tile: drawn).effectValue(size: box.size)
            let a = CGPoint(x: drawn.minX - box.minX, y: drawn.minY - box.minY).applying(ride)
            let b = CGPoint(x: drawn.maxX - box.minX, y: drawn.maxY - box.minY).applying(ride)
            XCTAssertEqual(a.x + box.minX, lerp(drawn.minX, 0, g), accuracy: 0.1)
            XCTAssertEqual(a.y + box.minY, lerp(drawn.minY, 0, g), accuracy: 0.1)
            XCTAssertEqual(b.x + box.minX, lerp(drawn.maxX, screen.width, g), accuracy: 0.1)
            XCTAssertEqual(b.y + box.minY, lerp(drawn.maxY, screen.height, g), accuracy: 0.1)
        }
    }
}
