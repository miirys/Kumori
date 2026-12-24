import XCTest
@testable import KumoriLaunch

final class BoundedWaitTests: XCTestCase {
    func testAFinishedTaskIsNotWaitedFor() async {
        let done = Task<Void, Never> {}
        await done.value
        let finished = await BoundedWait.finish(of: done, within: 30)
        XCTAssertTrue(finished)
    }

    func testATaskThatFinishesInTimeIsWaitedFor() async {
        let slow = Task<Void, Never> { try? await Task.sleep(nanoseconds: 50_000_000) }
        let finished = await BoundedWait.finish(of: slow, within: 30)
        XCTAssertTrue(finished)
    }

    /// The teardown of a stream on a dead network: nothing makes it end, so the wait has to.
    func testATaskThatNeverEndsIsGivenUpOn() async {
        let (never, end) = AsyncStream.makeStream(of: Void.self)
        let stuck = Task<Void, Never>.detached { for await _ in never {} }
        let started = Date()
        let finished = await BoundedWait.finish(of: stuck, within: 0.1)
        XCTAssertFalse(finished)
        XCTAssertLessThan(Date().timeIntervalSince(started), 10)
        end.finish()
    }
}
