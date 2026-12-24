import XCTest
@testable import KumoriLaunch

final class GuardedTests: XCTestCase {
    private final class Held {
        let onRelease: () -> Void
        init(_ onRelease: @escaping () -> Void) { self.onRelease = onRelease }
        deinit { onRelease() }
    }

    private final class Box {
        @Guarded var name: String?
        @Guarded var ended = false
        @Guarded var held: Held?
        func end() -> Bool { !_ended.exchange(true) }
    }

    func testAnOptionalStartsEmpty() {
        let box = Box()
        XCTAssertNil(box.name)
        box.name = "AV1"
        XCTAssertEqual(box.name, "AV1")
    }

    func testOnlyOneOfManyCallersEndsIt() {
        for _ in 0..<200 {
            let box = Box()
            let wins = NSLock()
            var count = 0
            DispatchQueue.concurrentPerform(iterations: 8) { _ in
                if box.end() { wins.withLock { count += 1 } }
            }
            XCTAssertEqual(count, 1)
        }
    }

    func testReadersAndWritersNeverSeeAHalfWrittenValue() {
        let box = Box()
        let names = ["AV1", "HEVC", String(repeating: "a long name kept on the heap ", count: 4)]
        DispatchQueue.concurrentPerform(iterations: 8) { n in
            for i in 0..<5_000 {
                if n % 2 == 0 { box.name = names[i % names.count] }
                else if let name = box.name { XCTAssertTrue(names.contains(name)) }
            }
        }
    }

    /// Letting go of a connection can call back into its owner, which reads the same value.
    func testWhatItReplacesMayReadItWhileBeingFreed() {
        let box = Box()
        var seen: Bool?
        box.held = Held { [unowned box] in seen = box.held == nil }
        box.held = nil
        XCTAssertEqual(seen, true)
    }
}
