import XCTest
@testable import KumoriLaunch

final class StreamProfilesTests: XCTestCase {
    private let mine = StreamValues(lines: 1440, fps: 60, bitrate: 40, codec: "AUTO", finerHud: false, reflex: true)

    private func values(_ p: StreamPreset, lines: Int = 2160, hz: Int = 60, _ allowed: @escaping (Int, Int) -> Bool = { _, _ in true }) -> StreamValues {
        p.values(displayLines: lines, displayHz: hz, allowed: allowed)
    }

    func testModesFitTheScreenAndThePlan() {
        XCTAssertEqual(values(.balanced), StreamValues(lines: 2160, fps: 60, bitrate: 0, codec: "AUTO", finerHud: false, reflex: true))
        XCTAssertEqual(values(.balanced, lines: 1080).lines, 1080)
        XCTAssertEqual(values(.balanced) { lines, _ in lines <= 1440 }.lines, 1440)
        XCTAssertEqual(values(.cinematic, lines: 2160) { _, fps in fps <= 60 }.fps, 60)
        XCTAssertEqual(values(.competitive).lines, 1080)
        XCTAssertEqual(values(.competitive).fps, 120)
        XCTAssertEqual(values(.saver).lines, 720)
        XCTAssertEqual(values(.saver).fps, 60)
    }

    func testAChangeByHandMakesItCustom() {
        var p = StreamProfiles()
        XCTAssertEqual(p.name(for: mine), .custom)
        let balanced = values(.balanced)
        p.use(.preset(.balanced), balanced, now: mine)
        XCTAssertEqual(p.name(for: balanced), .preset(.balanced))
        XCTAssertEqual(p.custom, mine)
        XCTAssertTrue(p.choices(for: balanced).contains(.custom), "What was set by hand is there to go back to")
        var changed = balanced
        changed.bitrate = 50
        XCTAssertEqual(p.name(for: changed), .custom)
        XCTAssertEqual(p.name(for: balanced), .preset(.balanced), "And the name is back when the change is taken back")
    }

    func testOwnProfiles() throws {
        var p = StreamProfiles()
        p.save("  Late   night ", mine)
        XCTAssertEqual(p.names, ["Late night"])
        XCTAssertEqual(p.name(for: mine), .saved("Late night"))
        XCTAssertTrue(p.has("Late night "))
        p.save("   ", mine)
        XCTAssertEqual(p.names.count, 1, "A name of spaces is none")
        let kept = try JSONDecoder().decode(StreamProfiles.self, from: JSONEncoder().encode(p))
        XCTAssertEqual(kept, p)
        p.delete("Late night")
        XCTAssertEqual(p.name(for: mine), .custom)
        XCTAssertTrue(p.names.isEmpty)
    }

    func testNamesAreCutShort() {
        XCTAssertEqual(StreamProfiles.tidy(String(repeating: "a", count: 50)).count, StreamProfiles.longestName)
    }
}
