import ImageIO
import SwiftUI
import UIKit

/// Where a piece of artwork comes from.
enum TVArtworkSource: Hashable {
    /// Catalogue art from the network.
    case remote(URL)
    /// Art drawn on the device from a seed, for fixtures and screenshots. Never touches the
    /// network. `delay` holds it back to imitate a slow download.
    case generated(seed: Int, delay: Int = 0)
    /// No artwork: the tile shows its title on a neutral panel.
    case missing

    /// Reads a catalogue URL. `fixture://art/<seed>` (optionally `?delay=<ms>`) is generated
    /// art, so fixture games can travel through the real `Game` model.
    init(_ string: String?) {
        guard let string, let url = URL(string: string) else {
            self = .missing
            return
        }
        if url.scheme == "fixture" {
            let seed = Int(url.lastPathComponent) ?? 0
            let delay = URLComponents(url: url, resolvingAgainstBaseURL: false)?
                .queryItems?.first { $0.name == "delay" }?.value.flatMap(Int.init) ?? 0
            self = .generated(seed: seed, delay: delay)
        } else {
            self = .remote(url)
        }
    }
}

/// Decoded artwork kept in memory, so a picture that is already on screen somewhere (a tile,
/// the background) is there from the first frame when another view shows it: a game's page
/// growing out of its tile, the background catching up with focus.
final class TVImageCache: @unchecked Sendable {
    static let shared = TVImageCache()
    private let images = NSCache<NSURL, UIImage>()
    private let lock = NSLock()

    /// A picture on its way, and who is waiting for it. Views asking for the same picture
    /// share one download, and it stops when the last of them has gone.
    private struct Flight {
        let task: Task<UIImage?, Never>
        var waiting: Set<UUID>
    }
    private var inFlight: [URL: Flight] = [:]
    /// Pictures being put on disk ahead of time, so a card that asks for one meanwhile waits
    /// for that download instead of starting a second.
    private var warming: [URL: Task<Data?, Never>] = [:]
    /// Its own session, with room on disk, so art seen once comes from the disk next time
    /// instead of the network, and more pictures download side by side. Little is kept in
    /// memory here: the decoded pictures above are what gets drawn.
    private let session: URLSession = {
        let c = URLSessionConfiguration.default
        c.urlCache = URLCache(memoryCapacity: 8 * 1024 * 1024, diskCapacity: 400 * 1024 * 1024)
        c.requestCachePolicy = .returnCacheDataElseLoad
        c.httpMaximumConnectionsPerHost = 10
        c.timeoutIntervalForRequest = 20
        return URLSession(configuration: c)
    }()
    /// The largest side a picture is decoded at: the width of a 4K screen, which the Apple TV
    /// draws its pages at. Only the full-screen art (a game's backdrop, a screenshot) is asked
    /// for this big; cards and posters come from the server already small.
    private static let maxPixels: CGFloat = 3840

    private init() {
        images.totalCostLimit = Self.budget(physical: ProcessInfo.processInfo.physicalMemory)
        // Pictures on screen are held by their views, so nothing visible goes away.
        NotificationCenter.default.addObserver(forName: UIApplication.didReceiveMemoryWarningNotification,
                                               object: nil, queue: nil) { [images] _ in images.removeAllObjects() }
    }

    /// Bytes of decoded pictures to keep: an eighth of the device's memory, and never more
    /// than a dozen 4K backdrops (33 MB each) next to the shelves' art.
    static func budget(physical: UInt64) -> Int {
        Int(min(physical / 8, 480 * 1024 * 1024))
    }

    func image(_ url: URL) -> UIImage? { images.object(forKey: url as NSURL) }

    /// A picture's bytes, for something that makes its own picture out of them.
    func bytes(_ url: URL) async -> Data? { await fetch(url) }

    /// Lets go of every decoded picture that isn't on screen. They come back from the disk.
    func trim() { images.removeAllObjects() }

    func load(_ url: URL) async -> UIImage? {
        if let hit = image(url) { return hit }
        let me = UUID()
        let task: Task<UIImage?, Never> = lock.withLock {
            if let running = inFlight[url] {
                inFlight[url]?.waiting.insert(me)
                return running.task
            }
            let t = Task.detached(priority: .userInitiated) { [self] () -> UIImage? in
                guard let data = await fetch(url), !Task.isCancelled else { return nil }
                guard let ready = TVImageCache.decode(data) else {
                    // Not a picture. Don't let the disk answer with it for ever.
                    forget(url)
                    return nil
                }
                // Kept before anyone hears about it, so there is no moment when the picture
                // is neither on its way nor here, and a second download can't start.
                images.setObject(ready, forKey: url as NSURL, cost: TVImageCache.cost(ready))
                return ready
            }
            inFlight[url] = Flight(task: t, waiting: [me])
            return t
        }
        return await withTaskCancellationHandler {
            let ready = await task.value
            leave(url, me)
            return ready
        } onCancel: {
            leave(url, me)
        }
    }

    /// One waiter is done with a picture, or gave up on it. The last one out stops it.
    private func leave(_ url: URL, _ who: UUID) {
        let abandoned: Flight? = lock.withLock {
            guard inFlight[url]?.waiting.remove(who) != nil, inFlight[url]?.waiting.isEmpty == true else { return nil }
            return inFlight.removeValue(forKey: url)
        }
        // Does nothing to a download that has finished.
        abandoned?.task.cancel()
    }

    /// A picture's bytes, from the disk or the network. Only a good answer counts: the disk
    /// cache keeps whatever the server said, and a kept error page would be served as this
    /// picture every time from then on.
    private func fetch(_ url: URL) async -> Data? {
        if let ahead = lock.withLock({ warming[url] }), let data = await ahead.value { return data }
        return await download(url)
    }

    private func download(_ url: URL) async -> Data? {
        guard let (data, response) = try? await session.data(from: url) else { return nil }
        if let http = response as? HTTPURLResponse, !(200..<300).contains(http.statusCode) {
            forget(url)
            return nil
        }
        return data
    }

    private func forget(_ url: URL) {
        session.configuration.urlCache?.removeCachedResponse(for: URLRequest(url: url))
    }

    /// Fetches and decodes pictures that are about to be shown, a few at a time, quietly.
    func prefetch(_ urls: [URL]) {
        quietly(urls.filter { image($0) == nil }) { _ = await TVImageCache.shared.load($0) }
    }

    /// Puts pictures on disk without decoding them, so they arrive at once when their card
    /// does. A decoded picture takes megabytes, and most of a library is never scrolled to.
    func warm(_ urls: [URL]) {
        quietly(urls.filter { image($0) == nil }) { await TVImageCache.shared.keep($0) }
    }

    private func keep(_ url: URL) async {
        let task: Task<Data?, Never>? = lock.withLock {
            guard inFlight[url] == nil, warming[url] == nil else { return nil }
            let t = Task.detached(priority: .utility) { [self] in await download(url) }
            warming[url] = t
            return t
        }
        guard let task else { return }
        _ = await task.value
        lock.withLock { warming[url] = nil }
    }

    private func quietly(_ urls: [URL], _ work: @escaping @Sendable (URL) async -> Void) {
        guard !urls.isEmpty else { return }
        Task.detached(priority: .utility) {
            await withTaskGroup(of: Void.self) { group in
                var it = urls.makeIterator()
                for _ in 0..<6 {
                    guard let u = it.next() else { break }
                    group.addTask { await work(u) }
                }
                while await group.next() != nil {
                    if let u = it.next() { group.addTask { await work(u) } }
                }
            }
        }
    }

    /// What a decoded picture takes in memory.
    static func cost(_ image: UIImage) -> Int {
        guard let cg = image.cgImage else { return Int(image.size.width * image.size.height * image.scale * image.scale * 4) }
        return cg.bytesPerRow * cg.height
    }

    /// Decoded here, off the main thread and at most `maxPixels` on a side, not on the
    /// first frame that draws it.
    private static func decode(_ data: Data) -> UIImage? {
        guard let source = CGImageSourceCreateWithData(data as CFData, [kCGImageSourceShouldCache: false] as CFDictionary) else { return nil }
        let options: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceShouldCacheImmediately: true,
            kCGImageSourceThumbnailMaxPixelSize: maxPixels,
        ]
        guard let cg = CGImageSourceCreateThumbnailAtIndex(source, 0, options as CFDictionary) else { return nil }
        return UIImage(cgImage: cg)
    }
}

extension TVArtworkSource {
    var remoteURL: URL? {
        if case .remote(let u) = self { return u }
        return nil
    }
}

/// The picture one view is showing.
@MainActor
final class TVPicture: ObservableObject {
    @Published private(set) var image: UIImage?
    /// The address `image` came from.
    private(set) var url: URL?
    /// It had to be loaded, so it fades up. One that was in memory is there at once.
    private(set) var late = false

    init(_ url: URL) { recall(url) }

    func show(_ image: UIImage?, from url: URL, late: Bool = false) {
        self.late = late
        self.image = image
        self.url = url
    }

    /// Takes the picture from memory if it is there, without waiting for a frame.
    @discardableResult
    func recall(_ url: URL) -> Bool {
        if image != nil, self.url == url { return true }
        guard let hit = TVImageCache.shared.image(url) else { return false }
        show(hit, from: url)
        return true
    }

    fileprivate func drop() { image = nil }
}

/// Pictures whose views have gone off screen. A lazy stack keeps every row it has ever made,
/// and each card in it kept its picture, so scrolling through a big library held all of it
/// decoded, past any limit on the cache. The ones that left longest ago let go of theirs once
/// they add up to too much. The latest keep them, so a screen that is only covered, by a
/// game's page or a stream, comes back whole.
@MainActor
final class TVRestingPictures {
    static let shared = TVRestingPictures(limit: 160 * 1024 * 1024)
    private struct Entry { weak var picture: TVPicture? }
    private var entries: [Entry] = []
    private let limit: Int

    init(limit: Int) { self.limit = limit }

    func left(_ picture: TVPicture) {
        back(picture)
        entries.append(Entry(picture: picture))
        var total = 0
        var kept: [Entry] = []
        for e in entries.reversed() {
            guard let p = e.picture, let image = p.image else { continue }
            total += TVImageCache.cost(image)
            if total <= limit { kept.append(e) } else { p.drop() }
        }
        entries = kept.reversed()
    }

    func back(_ picture: TVPicture) {
        entries.removeAll { $0.picture == nil || $0.picture === picture }
    }
}

/// A catalogue picture: from memory at once when it's there, otherwise faded in once loaded.
private struct TVRemoteImage: View {
    let url: URL
    let fades: Bool
    /// Told true once the picture covers its frame, and false when it has to load again.
    let arrived: (Bool) -> Void
    @StateObject private var picture: TVPicture

    init(url: URL, fades: Bool, arrived: @escaping (Bool) -> Void) {
        self.url = url
        self.fades = fades
        self.arrived = arrived
        _picture = StateObject(wrappedValue: TVPicture(url))
    }

    var body: some View {
        ZStack {
            if let image = picture.image {
                Image(uiImage: image).resizable().aspectRatio(contentMode: .fill)
            }
        }
        .modifier(ArtArrival(shown: picture.image != nil, fades: fades && picture.late))
        .onAppear {
            TVRestingPictures.shared.back(picture)
            picture.recall(url)
        }
        .onDisappear { TVRestingPictures.shared.left(picture) }
        // Runs again each time the picture comes back on screen (from another tab, from a
        // stream). It is usually still here then: loading it again blanked it and faded it
        // back in.
        .task(id: url) {
            if picture.recall(url) {
                arrived(true)
                return
            }
            arrived(false)
            picture.show(nil, from: url)
            let got = await TVImageCache.shared.load(url)
            if Task.isCancelled { return }
            picture.show(got, from: url, late: true)
            if got != nil {
                // After the fade, so the panel underneath goes only once it is covered.
                try? await Task.sleep(for: .milliseconds(200))
                if !Task.isCancelled { arrived(true) }
            }
        }
    }
}

/// Art fading up once it is there. Only the opacity moves. Loaded inside `withAnimation`, the
/// art's size went along with the fade, and a picture that arrived while a game's page was
/// growing trailed behind the page, with a black band beside and under it.
private struct ArtArrival: ViewModifier {
    let shown: Bool
    let fades: Bool
    @Environment(\.tvReduceMotion) private var reduced

    func body(content: Content) -> some View {
        let fade: Animation? = shown && fades ? TVMotion.artFade(reduced: reduced) : nil
        content.animation(fade) { view in
            view.opacity(shown ? 1.0 : 0.0)
        }
    }
}

/// Game artwork in a fixed frame.
///
/// The frame never changes size while the image loads, and the image arrives by opacity
/// alone, so focus and layout stay put (no scale-in, which moved tiles under focus before).
/// The parent sets the width; the height follows `shape`.
struct TVArtwork: View {
    let source: TVArtworkSource
    let title: String
    var shape: TVLockupShape = .landscape
    /// Show the title on the placeholder. Off for backdrops.
    var titleOnPlaceholder = true
    /// Fill whatever frame the parent gives, cropping the art, instead of keeping `shape`.
    /// For backdrops.
    var fill = false
    /// Show the neutral panel while the art loads. Off for the blurred background, which
    /// keeps the art it has until the new one is ready.
    var placeholder = true
    /// Fade the art up when it has had to load. Off where something else covers it until then.
    var fades = true

    @Environment(\.tvReduceMotion) private var reduced
    @State private var generatedReady = false
    /// The art has had long enough that it is missing or slow, not just on its way. Until
    /// then the placeholder carries no title, so names never flash up under arriving art.
    @State private var overdue = false
    /// The remote picture has loaded and is showing.
    @State private var arrived = false

    var body: some View {
        Group {
            if fill {
                Color.clear.overlay { content }
            } else {
                Color.clear.aspectRatio(shape.aspect, contentMode: .fit).overlay { content }
            }
        }
        .clipped()
        .accessibilityHidden(true)
        // A new picture in the same view has not arrived yet; the last one's flag would hide
        // the panel (and the name, if it never loads) over an empty frame.
        .onChange(of: source) { _, _ in arrived = false }
    }

    @ViewBuilder private var content: some View {
        ZStack {
            if placeholder { placeholderPanel.opacity(artReady ? 0 : 1) }
            switch source {
            case .remote(let url):
                TVRemoteImage(url: url, fades: fades) { arrived = $0 }
            case .generated(let seed, let delay):
                // With no delay it is "already downloaded": there from the first frame.
                let ready = generatedReady || delay == 0
                ZStack {
                    if ready { GeneratedArt(seed: seed, title: title) }
                }
                .modifier(ArtArrival(shown: ready, fades: fades))
                .task(id: seed) {
                    guard delay > 0 else { return }
                    try? await Task.sleep(for: .milliseconds(delay))
                    if !Task.isCancelled { generatedReady = true }
                }
            case .missing:
                EmptyView()
            }
        }
    }

    /// The picture is decoded and in memory, so it is (or is about to be) on screen.
    private var artReady: Bool {
        switch source {
        case .remote(let url): return arrived || TVImageCache.shared.image(url) != nil
        case .generated: return true
        case .missing: return false
        }
    }

    private var placeholderPanel: some View {
        ZStack {
            TVColor.placeholder
            if titleOnPlaceholder {
                Text(title)
                    .font(TVType.body.weight(.semibold))
                    .foregroundStyle(TVColor.secondary)
                    .multilineTextAlignment(.center)
                    .lineLimit(3)
                    .minimumScaleFactor(0.7)
                    .padding(TVTokens.group)
                    // Never over art that has arrived: during a card's or page's fade the
                    // layers below the picture show through, and the name leaked out.
                    .opacity((overdue && !artReady) || source == .missing ? 1 : 0)
            }
        }
        .task(id: source) {
            overdue = false
            guard source != .missing else { return }
            try? await Task.sleep(for: .milliseconds(1500))
            if !Task.isCancelled, !artReady { withAnimation(reduced ? TVMotion.reducedFade : .easeOut(duration: 0.3)) { overdue = true } }
        }
    }
}

/// Full-bleed artwork behind a page, with a scrim on the text side. When the source changes
/// it waits for focus to rest (`TVMotion.artDwell`) and then cross-fades, so flicking across a
/// shelf doesn't strobe the background. No pan or zoom. Its bottom dissolves into whatever
/// is behind it: the canvas on a game's page, the blurred background on Home.
struct TVBackdrop: View {
    let source: TVArtworkSource
    var textEdge: Edge = .leading
    /// How long one picture takes to replace another.
    var crossing: Double = 0.18

    @Environment(\.tvReduceMotion) private var reduced
    @State private var shown: TVArtworkSource?

    var body: some View {
        ZStack {
            if let shown {
                TVArtwork(source: shown, title: "", titleOnPlaceholder: false, fill: true, placeholder: false)
                    .id(shown)
                    .transition(.tvCover(crossing))
            }
            TVScrim(edge: textEdge)
        }
        // Dissolve the bottom away so shelves below sit on a calm ground.
        .mask {
            LinearGradient(stops: [.init(color: .black, location: 0), .init(color: .black, location: 0.5),
                                   .init(color: .clear, location: 1)],
                           startPoint: .top, endPoint: .bottom)
        }
        .ignoresSafeArea()
        .accessibilityHidden(true)
        .task(id: source) {
            if shown == nil {
                shown = source
                return
            }
            try? await Task.sleep(for: TVMotion.artDwell)
            if Task.isCancelled { return }
            // Ready before it replaces the old one, or the screen fades to an empty frame
            // and the new picture pops in a moment later.
            if let url = source.remoteURL { _ = await TVImageCache.shared.load(url) }
            if Task.isCancelled { return }
            withAnimation(reduced ? nil : .easeInOut(duration: crossing)) { shown = source }
        }
    }
}
