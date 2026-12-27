import CoreVideo
import XCTest
@testable import Kumori

/// The filters drawn by the graphics chip on a small made-up picture.
final class PictureFilterTests: XCTestCase {
    private let width = 64, height = 36

    /// A picture that gets brighter to the right, in one colour.
    private func picture(_ format: OSType = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, cb: UInt8 = 90, cr: UInt8 = 170) throws -> CVPixelBuffer {
        var made: CVPixelBuffer?
        CVPixelBufferCreate(nil, width, height, format, [kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](),
                                                         kCVPixelBufferMetalCompatibilityKey as String: true] as CFDictionary, &made)
        let b = try XCTUnwrap(made)
        CVPixelBufferLockBaseAddress(b, [])
        defer { CVPixelBufferUnlockBaseAddress(b, []) }
        let luma = try XCTUnwrap(CVPixelBufferGetBaseAddressOfPlane(b, 0)).assumingMemoryBound(to: UInt8.self)
        let chroma = try XCTUnwrap(CVPixelBufferGetBaseAddressOfPlane(b, 1)).assumingMemoryBound(to: UInt8.self)
        for y in 0..<height { for x in 0..<width { luma[y * CVPixelBufferGetBytesPerRowOfPlane(b, 0) + x] = UInt8(80 + x) } }
        for y in 0..<height / 2 { for x in 0..<width / 2 {
            chroma[y * CVPixelBufferGetBytesPerRowOfPlane(b, 1) + 2 * x] = cb
            chroma[y * CVPixelBufferGetBytesPerRowOfPlane(b, 1) + 2 * x + 1] = cr
        } }
        return b
    }

    private func read(_ b: CVPixelBuffer, _ plane: Int, _ x: Int, _ y: Int) -> Int {
        CVPixelBufferLockBaseAddress(b, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(b, .readOnly) }
        return Int(CVPixelBufferGetBaseAddressOfPlane(b, plane)!.assumingMemoryBound(to: UInt8.self)[y * CVPixelBufferGetBytesPerRowOfPlane(b, plane) + x])
    }

    private func draw(_ b: CVPixelBuffer, _ set: [(String, [String: Double])]) throws -> CVPixelBuffer {
        let pass = FilterPass()
        try XCTSkipUnless(pass.ready(), "no graphics chip here")
        pass.use(FilterNumbers(set.map { PictureFilter(id: $0.0, values: $0.1) }))
        let drawn = expectation(description: "drawn")
        nonisolated(unsafe) var out: CVPixelBuffer?
        guard case .drawing = pass.draw(b, done: { out = $0; drawn.fulfill() }) else { throw XCTSkip("this format can't be drawn here") }
        wait(for: [drawn], timeout: 10)
        let made = try XCTUnwrap(out)
        XCTAssertFalse(made === b, "drawing failed")
        XCTAssertEqual(CVPixelBufferGetPixelFormatType(made), CVPixelBufferGetPixelFormatType(b))
        return made
    }

    func testNothingInUseLeavesThePictureAlone() throws {
        let pass = FilterPass()
        pass.use(FilterNumbers([]))
        guard case .asItIs = pass.draw(try picture(), done: { _ in XCTFail("drawn") }) else { return XCTFail("not left alone") }
    }

    /// Letterbox changes nothing but its bars, which shows that everything else comes back as it was.
    func testWhatNoFilterTouchesStays() throws {
        for format in [kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, kCVPixelFormatType_420YpCbCr8BiPlanarFullRange] {
            let b = try picture(format), out = try draw(b, [("letterbox", ["size": 50])])
            XCTAssertEqual(read(out, 0, 30, 1), format == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange ? 0 : 16, "the bar is black")
            for x in stride(from: 1, to: width, by: 7) {
                XCTAssertEqual(read(out, 0, x, 18), read(b, 0, x, 18), accuracy: 1)
            }
            XCTAssertEqual(read(out, 1, 20, 9), 90, accuracy: 1)
            XCTAssertEqual(read(out, 1, 21, 9), 170, accuracy: 1)
        }
    }

    func testBlackAndWhiteHasNoColour() throws {
        let out = try draw(try picture(), [("mono", ["amount": 100])])
        XCTAssertEqual(read(out, 1, 20, 9), 128, accuracy: 1)
        XCTAssertEqual(read(out, 1, 21, 9), 128, accuracy: 1)
        XCTAssertLessThan(read(out, 0, 4, 18), read(out, 0, 60, 18))
    }

    func testExposureMakesItBrighter() throws {
        let b = try picture(cb: 128, cr: 128), out = try draw(b, [("brightness", ["exposure": 50])])
        XCTAssertGreaterThan(read(out, 0, 30, 18), read(b, 0, 30, 18) + 15)
    }

    /// All that work from small copies of the picture at once, on an even grey they can't change much.
    func testSmallCopies() throws {
        let b = try picture(cb: 128, cr: 128)
        let out = try draw(b, [("details", ["clarity": 100, "toning": 0, "bloom": 0]), ("tilt", ["blur": 100, "area": 0, "place": 0])])
        for x in stride(from: 12, to: 52, by: 8) { XCTAssertEqual(read(out, 0, x, 18), read(b, 0, x, 18), accuracy: 6) }
    }
}
