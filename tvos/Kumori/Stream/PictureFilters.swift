import Foundation

/// The filters over the picture and their profiles: what the Overlay tab changes and what
/// `FilterPass` draws.
@MainActor
final class PictureFilters: ObservableObject {
    @Published private(set) var book: FilterBook
    /// The picture as it comes, for as long as it is compared.
    @Published var bare = false { didSet { if bare != oldValue { apply() } } }
    /// Why filters can't be seen, or not at full speed.
    @Published private(set) var trouble: FilterPass.Trouble?

    let pass = FilterPass()
    private let settings: Settings
    private var saving: Task<Void, Never>?

    init(settings: Settings) {
        self.settings = settings
        book = FilterBook(json: settings.filters)
        pass.onTrouble = { [weak self] now in MainActor.assumeIsolated { self?.trouble = now } }
        apply()
    }

    /// Changes the book, draws with it at once and keeps it.
    @discardableResult func edit<T>(_ change: (inout FilterBook) -> T) -> T {
        var next = book
        let result = change(&next)
        guard next != book else { return result }
        book = next
        apply()
        // A slider held down changes it many times a second.
        saving?.cancel()
        saving = Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(400))
            if !Task.isCancelled { self?.save() }
        }
        return result
    }

    func save() {
        saving?.cancel()
        settings.filters = book.json
    }

    private func apply() { pass.use(book.on && !bare ? FilterNumbers(book.stack.filter(\.on)) : nil) }
}
