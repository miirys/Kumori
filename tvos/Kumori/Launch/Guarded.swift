import Foundation

/// A value that more than one thread reads and writes, kept whole by a lock.
///
/// The value it held is let go after the lock is, so whatever that frees may use this again.
@propertyWrapper
final class Guarded<Value>: @unchecked Sendable {
    private let lock = NSLock()
    private var value: Value

    init(wrappedValue: Value) { value = wrappedValue }

    var wrappedValue: Value {
        get {
            lock.lock()
            defer { lock.unlock() }
            return value
        }
        set { exchange(newValue) }
    }

    /// Stores `next` and returns what was there, in one step.
    @discardableResult
    func exchange(_ next: Value) -> Value {
        var held = next
        lock.lock()
        swap(&value, &held)
        lock.unlock()
        return held
    }
}
