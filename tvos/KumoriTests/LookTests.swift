import XCTest
@testable import Kumori

/// The parts of the look that are worked out rather than drawn.
final class LookTests: XCTestCase {
    /// A picture of `w` × `h` with `draw` giving each pixel's red, green, blue and alpha.
    private func ink(_ w: Int, _ h: Int, _ draw: (Int, Int) -> (Int, Int, Int, Int)) -> (box: CGRect?, px: [UInt8]) {
        var px = [UInt8](repeating: 0, count: w * h * 4)
        for y in 0..<h {
            for x in 0..<w {
                let c = draw(x, y), n = (y * w + x) * 4
                for (k, v) in [c.0, c.1, c.2].enumerated() { px[n + k] = UInt8(v * c.3 / 255) }
                px[n + 3] = UInt8(c.3)
            }
        }
        let box = px.withUnsafeMutableBufferPointer { LogoInk.ink($0.baseAddress!, w, h) }
        return (box, px)
    }

    func testALogoIsCutToWhatIsDrawn() {
        let r = ink(80, 40) { x, y in (20..<60).contains(x) && (10..<30).contains(y) ? (250, 250, 250, 255) : (0, 0, 0, 0) }
        XCTAssertEqual(r.box, CGRect(x: 20, y: 10, width: 40, height: 20))
    }

    func testDarkLetteringTurnsWhite() {
        let r = ink(80, 40) { x, y in (20..<60).contains(x) && (10..<30).contains(y) ? (12, 12, 14, 255) : (0, 0, 0, 0) }
        XCTAssertNotNil(r.box)
        XCTAssertGreaterThan(r.px[(20 * 80 + 40) * 4], 230)
    }

    func testAPictureWithAFullBackgroundIsNoLogo() {
        XCTAssertNil(ink(40, 40) { x, _ in (x * 6, 90, 40, 255) }.box)
    }

    func testTheLightsRestInOppositeCorners() {
        let size = CGSize(width: 410, height: 231)
        let left = GleamLight.corner(size: size, radius: 16, right: false), right = GleamLight.corner(size: size, radius: 16, right: true)
        XCTAssertEqual(left + right, 1, accuracy: 0.0001)
        let light = GleamLight()
        light.light(true, size: size, radius: 16, reduced: false)
        var now = Date()
        for _ in 0..<400 { now += 1.0 / 60; light.step(to: now) }
        XCTAssertTrue(light.resting)
        XCTAssertEqual(light.head, left, accuracy: 0.001)
        XCTAssertEqual(light.amount.x, 1, accuracy: 0.001)
    }

    func testABrightBackgroundIsHeldDown() {
        var px = [UInt8](repeating: 255, count: 240 * 135 * 4)
        AmbientFrost.tone(&px, hue: SIMD3(repeating: 1))
        XCTAssertLessThanOrEqual(px[0], 66)
    }

    func testAWholeSentenceIsKept() {
        let text = "Hydrofoil racing across storm fronts of every kind. Read the swell, cut the corner, and hold the line when the wave breaks over the bow and the lights of the harbour go out one after another."
        XCTAssertEqual(TVGameTile.fitted(text, width: 360), "Hydrofoil racing across storm fronts of every kind.")
    }
}
