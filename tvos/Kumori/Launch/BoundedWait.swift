import Foundation

/// Waits for work that may never finish, but only so long. A task group can't do this: it
/// returns when all its children have, and a child waiting for a task it can't cancel holds
/// the group open past any deadline.
enum BoundedWait {
    /// Returns true when `task` finished within `seconds`, false when the time ran out first.
    /// The task itself carries on either way.
    @discardableResult
    static func finish(of task: Task<Void, Never>, within seconds: Double) async -> Bool {
        let once = Once()
        let clock = Task {
            try? await Task.sleep(nanoseconds: UInt64(max(0, seconds) * 1_000_000_000))
            once.settle(false)
        }
        Task {
            await task.value
            once.settle(true)
            clock.cancel()
        }
        return await withCheckedContinuation { once.wait($0) }
    }

    /// Hands the first result to the one waiting, whichever of the two comes first.
    private final class Once: @unchecked Sendable {
        private let lock = NSLock()
        private var result: Bool?
        private var waiter: CheckedContinuation<Bool, Never>?

        func settle(_ value: Bool) {
            lock.lock()
            guard result == nil else { lock.unlock(); return }
            result = value
            let waiting = waiter
            waiter = nil
            lock.unlock()
            waiting?.resume(returning: value)
        }

        func wait(_ continuation: CheckedContinuation<Bool, Never>) {
            lock.lock()
            if let result {
                lock.unlock()
                continuation.resume(returning: result)
                return
            }
            waiter = continuation
            lock.unlock()
        }
    }
}
