import XCTest
@testable import KumoriLaunch

final class DlssTests: XCTestCase {
    private func overrides(_ model: DlssModel = .game, _ quality: DlssQuality = .game, scale: Int = 65, rays: DlssModel = .game,
                           framesModel: DlssModel = .game, frames: DlssFrames = .game) -> DlssOverrides {
        DlssOverrides(model: model, quality: quality, scale: scale, rays: rays, framesModel: framesModel, frames: frames)
    }

    func testNothingChosenAsksForNothing() {
        XCTAssertTrue(overrides().isDefault)
        XCTAssertEqual(overrides().srScale, 100)
    }

    func testPresetsAreNumberedFromTwo() {
        XCTAssertEqual(DlssModel(rawValue: "a").wire, 2)
        XCTAssertEqual(DlssModel(rawValue: "k").wire, 12)
        XCTAssertEqual(DlssModel(rawValue: "m").wire, 14)
        XCTAssertEqual(DlssModel.name(wire: 12), "Preset K")
        XCTAssertEqual(DlssModel.name(wire: 1), "Recommended")
    }

    func testAQualityBringsAModel() {
        let o = overrides(.game, .performance)
        XCTAssertEqual([o.srModel, o.srMode, o.srScale], [1, 1, 50])
        XCTAssertEqual(overrides(.game, .custom, scale: 20).srScale, 33)
        XCTAssertEqual(overrides(.game, .custom, scale: 80).srScale, 80)
    }

    func testMultiplierIsDynamic() {
        let j = overrides(frames: .x4).json
        XCTAssertEqual(j["fgMode"] as? Int, 1)
        XCTAssertEqual(j["fgModel"] as? Int, 1)
        XCTAssertEqual(j["fgMultiplier"] as? Int, 4)
        let still = overrides(framesModel: DlssModel(rawValue: "b")).json
        XCTAssertEqual(still["fgMode"] as? Int, 0)
        XCTAssertEqual(still["fgModel"] as? Int, 3)
        XCTAssertEqual(still["fgMultiplier"] as? Int, 0)
    }

    func testWhatThePlanHas() {
        XCTAssertTrue(DlssFrames.x6.allowed([]), "A plan that doesn't say has them all")
        XCTAssertTrue(DlssFrames.x4.allowed(["3X", "4X"]))
        XCTAssertFalse(DlssFrames.x6.allowed(["3X", "4X"]))
        XCTAssertTrue(DlssFrames.game.allowed(["3X"]))
    }

    func testTheRigsWord() {
        XCTAssertNil(DlssState(message: Data("hello".utf8)))
        XCTAssertNil(DlssState(message: Data(#"{"messageType":"Other","data":"{}"}"#.utf8)))
        let real = DlssState(message: Data([1, 0, 9]) + Data(#"{"messageType":"DlssState","data":"{\"srOverrideActive\":true,\"fgOverrideActive\":true,\"fgCurrentMultiplier\":3}"}"#.utf8))
        XCTAssertEqual(real, DlssState(scaling: true, frames: true, multiplier: 3))
    }

    func testLines() {
        var asked = overrides(.recommended, .quality)
        asked.fgModel = 1
        let granted = DlssGrant(srModel: 1, rrModel: 0, fgModel: 1)
        XCTAssertEqual(DlssLine.lines(asked: asked, granted: granted, state: nil).map(\.value), ["Recommended", "Recommended"])
        let on = DlssLine.lines(asked: asked, granted: granted, state: DlssState(scaling: true, frames: true, multiplier: 3))
        XCTAssertEqual(on.map(\.value), ["Recommended, on", "Recommended, 3x"])
        XCTAssertEqual(DlssLine.lines(asked: asked, granted: DlssGrant(), state: nil), [DlssLine(name: "DLSS", value: "Not available")])
        XCTAssertTrue(DlssLine.lines(asked: DlssOverrides(), granted: DlssGrant(), state: nil).isEmpty)
    }
}
