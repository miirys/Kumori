#if DEBUG
import Foundation

@_silgen_name("backtrace") private func readStack(_ into: UnsafeMutablePointer<UnsafeMutableRawPointer?>, _ most: Int32) -> Int32
@_silgen_name("backtrace_symbols_fd") private func writeStack(_ from: UnsafeMutablePointer<UnsafeMutableRawPointer?>, _ count: Int32, _ file: Int32)

/// Made before the signal can come: nothing may be allocated in its handler.
private nonisolated(unsafe) let frames = UnsafeMutablePointer<UnsafeMutableRawPointer?>.allocate(capacity: 160)

/// Under the fixtures, prints where the main thread is once it has not answered for ten seconds.
/// A UI test only says that the app timed out. Look for "main thread stopped" in the app's
/// output in the result bundle.
enum MainThreadWatch {
    /// Call on the main thread, once.
    static func start() {
        let main = pthread_self()
        frames.initialize(repeating: nil, count: 160)
        signal(SIGUSR2) { _ in writeStack(frames, readStack(frames, 160), STDERR_FILENO) }
        Thread.detachNewThread {
            let answered = DispatchSemaphore(value: 0)
            while true {
                DispatchQueue.main.async { answered.signal() }
                if answered.wait(timeout: .now() + 10) == .timedOut {
                    for _ in 0..<3 {
                        fputs("main thread stopped:\n", stderr)
                        pthread_kill(main, SIGUSR2)
                        Thread.sleep(forTimeInterval: 1)
                    }
                    answered.wait()
                }
                Thread.sleep(forTimeInterval: 2)
            }
        }
    }
}
#endif
