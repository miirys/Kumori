import CoreImage
import SwiftUI
import UIKit
import simd

// The living background behind Home, Library, Search and Settings. With Dynamic Background on it
// is the art of the game that has focus, frosted, darkened so text on it stays readable, and
// drifting very slowly; when focus rests on another game the new art blooms in over the old one.
// With it off, two soft lights of a warm grey wander over black.

/// Which game's art the background shows. One per `MainView`; anything that puts focus on a
/// game tells it, and only the background itself watches it, so moving focus redraws nothing
/// else.
@MainActor
final class TVAmbient: ObservableObject {
    @Published private(set) var source: TVArtworkSource = .missing
    /// The picture for `source`, already downloaded, shrunk and frosted, so the background
    /// never fades in to an empty frame and then pops the art in. Nil if it couldn't load.
    private(set) var image: UIImage?
    private var pending: Task<Void, Never>?
    /// Dynamic Background is on. Off, only which game has focus is kept, and nothing is frosted.
    var frosts = true {
        didSet { if frosts, !oldValue, image == nil { set(source) } }
    }

    /// The background belongs to Home's banner, not to a tile further down. The banner's own
    /// picture steps back while it doesn't.
    @Published private(set) var onBanner = true

    /// Show `source` once focus has rested on it for a moment, so flicking along a shelf
    /// doesn't strobe the whole screen, and once its picture is ready.
    func show(_ source: TVArtworkSource, banner: Bool = false) { change(to: source, banner: banner, after: TVAmbient.dwell) }

    /// Show `source` as soon as its picture is ready, without the dwell. For the first frame
    /// of a screen.
    func set(_ source: TVArtworkSource) { change(to: source, banner: true, after: .zero) }

    private func change(to source: TVArtworkSource, banner: Bool, after dwell: Duration) {
        pending?.cancel()
        guard needs(source) || banner != onBanner else { return }
        pending = Task { [weak self] in
            if dwell > .zero { try? await Task.sleep(for: dwell) }
            guard !Task.isCancelled, let self else { return }
            // At once: the banner's picture shouldn't wait for a frosted one.
            if onBanner != banner { onBanner = banner }
            guard needs(source) else { return }
            let image = frosts ? await TVAmbient.load(source) : nil
            guard !Task.isCancelled else { return }
            self.image = image
            self.source = source
        }
    }

    /// `source` isn't up, or its picture couldn't load last time.
    private func needs(_ source: TVArtworkSource) -> Bool {
        source != .missing && (source != self.source || (frosts && image == nil))
    }

    /// Downloads (or reads from the shared cache), shrinks and frosts a picture, once, off
    /// the main thread. The background then only moves a finished picture: before, it
    /// blurred the art again on the GPU on every frame of every crossfade.
    private static func load(_ source: TVArtworkSource) async -> UIImage? {
        let small: CGImage?
        switch source {
        case .remote(let url):
            // Through the shared image cache: the cards and the hero have usually decoded this
            // picture already (off the main thread), so it is there at once, and otherwise it
            // is fetched once with a disk cache instead of again on every focus change.
            guard let full = await TVImageCache.shared.load(url) else { return nil }
            let w = full.size.width, h = full.size.height
            guard w > 0, h > 0 else { return nil }
            let thumb = w > 640 ? await full.byPreparingThumbnail(ofSize: CGSize(width: 640, height: (640 * h / w).rounded())) : nil
            small = thumb?.cgImage ?? full.cgImage
        case .generated(let seed, _):
            // Fixture art, drawn here so screenshots show the same frosted picture.
            let renderer = ImageRenderer(content: GeneratedArt(seed: seed).frame(width: 640, height: 360))
            renderer.scale = 1
            small = renderer.cgImage
        case .missing:
            return nil
        }
        guard let small else { return nil }
        return await Task.detached(priority: .userInitiated) { AmbientFrost.frost(small) }.value
    }

    nonisolated static let dwell: Duration = .milliseconds(260)
}

private struct TVAmbientKey: EnvironmentKey {
    static let defaultValue: TVAmbient? = nil
}

extension EnvironmentValues {
    /// The background to tell when a game gets focus. Nil outside `MainView`.
    var tvAmbient: TVAmbient? {
        get { self[TVAmbientKey.self] }
        set { self[TVAmbientKey.self] = newValue }
    }
}

/// The background itself. Put it behind the tab view, full bleed.
///
/// A new game's art fades in on top of the old one, which stays fully drawn underneath until
/// the new one has covered it. Fading one out while the other fades in would let the ground
/// show through halfway, and the whole screen would dim and brighten on every move.
struct TVAmbientBackdrop: View {
    @ObservedObject var ambient: TVAmbient
    /// Dynamic Background: the art of the game with focus, rather than the lights.
    var dynamic = true
    /// Behind Settings it is held back, so long lists are read on something quiet.
    var quiet = false
    /// Nobody sees it: a game's page or a stream covers all of it, so it holds still.
    var covered = false
    @Environment(\.tvReduceMotion) private var reduced
    @Environment(\.tvReduceTransparency) private var opaque
    @State private var layers: [AmbientLayer] = []
    /// The latest picture asked for while three were still on their way.
    @State private var waiting: AmbientLayer?

    private var art: Bool { dynamic && !layers.isEmpty }

    var body: some View {
        ZStack {
            TVColor.canvas
            if !opaque {
                AmbientLights(held: covered || art)
                ZStack {
                    if art { pictures.transition(.opacity) }
                }
                .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.9), value: art)
            }
            TVColor.canvas
                .opacity(quiet ? 0.55 : 0)
                .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.5), value: quiet)
        }
        .ignoresSafeArea()
        .allowsHitTesting(false)
        .accessibilityHidden(true)
        // Told by the picture, not by its game: a game whose picture couldn't load leaves the
        // last one up, and its own comes in if a later try gets it.
        .onAppear { if ambient.image != nil { add(ambient.source) } }
        .onChange(of: ambient.image) { _, now in if now != nil { add(ambient.source) } }
    }

    private var pictures: some View {
        ZStack {
            TVColor.canvas
            ForEach(layers) { layer in
                if let image = layer.image {
                    AmbientDrift(image: image, drifting: !reduced, held: covered)
                        .modifier(AmbientFadeIn(duration: reduced ? 0.1 : Self.fade))
                }
            }
            // The veil: dark enough that secondary text clears 4.5:1 on the brightest art,
            // darker still at the bottom where shelves and captions sit.
            LinearGradient(
                stops: [
                    .init(color: .black.opacity(0.5), location: 0),
                    .init(color: .black.opacity(0.6), location: 0.45),
                    .init(color: .black.opacity(0.84), location: 1),
                ],
                startPoint: .top, endPoint: .bottom
            )
            // The edges of the screen sit back.
            RadialGradient(colors: [.clear, .black.opacity(0.5)], center: .center,
                           startRadius: 360, endRadius: 1200)
        }
    }

    /// How long a new picture takes to cover the old one.
    static let fade: Double = 1.1

    private func add(_ source: TVArtworkSource) {
        guard source != .missing else { return }
        guard layers.last?.source != source else {
            waiting = nil
            return
        }
        // At most three at once while focus is moving quickly, so nothing piles up. The next
        // one waits for room: taking the oldest away early, while the ones over it were still
        // half faded in, blinked the whole background darker.
        let layer = AmbientLayer(source: source, image: ambient.image)
        guard layers.count < 3 else {
            waiting = layer
            return
        }
        cover(with: layer)
    }

    private func cover(with layer: AmbientLayer) {
        layers.append(layer)
        // Older pictures go once the new one covers them.
        DispatchQueue.main.asyncAfter(deadline: .now() + Self.fade + 0.1) {
            guard let index = layers.firstIndex(where: { $0.id == layer.id }) else { return }
            layers.removeFirst(index)
            if let next = waiting {
                waiting = nil
                cover(with: next)
            }
        }
    }
}

private struct AmbientLayer: Identifiable {
    let id = UUID()
    let source: TVArtworkSource
    let image: UIImage?
}

/// Fades a picture in once, when it is added.
private struct AmbientFadeIn: ViewModifier {
    let duration: Double
    @State private var shown = false

    func body(content: Content) -> some View {
        content
            .opacity(shown ? 1 : 0)
            .onAppear {
                withAnimation(.easeInOut(duration: duration)) { shown = true }
            }
    }
}

/// Two soft lights that wander over black and never come round to quite the same place. A few
/// steps a second are enough: they are so soft that no single one can be seen.
private struct AmbientLights: View {
    let held: Bool
    @Environment(\.tvReduceMotion) private var reduced
    @State private var clock = AmbientClock()

    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 20, paused: held || reduced)) { context in
            let at = AmbientPath(seconds: held || reduced ? clock.seconds : clock.step(to: context.date))
            GeometryReader { geo in
                Rectangle()
                    .fill(Color.black)
                    .colorEffect(ShaderLibrary.kumoriAmbient(.float2(geo.size), .float4(at.first.x, at.first.y, at.second.x, at.second.y),
                                                             .float2(at.swell)))
            }
        }
    }
}

/// Seconds the lights have moved. Time they were held still doesn't count, so they carry on
/// from where they stopped.
private final class AmbientClock {
    private(set) var seconds: Double = 0
    private var last: Date?

    func step(to now: Date) -> Double {
        seconds += min(0.1, max(0, last.map { now.timeIntervalSince($0) } ?? 0))
        last = now
        return seconds
    }
}

/// Where the two lights are, over the screen, and how large.
struct AmbientPath {
    let first: CGPoint
    let second: CGPoint
    let swell: CGPoint

    init(seconds t: Double) {
        func wave(_ period: Double) -> Double { sin(2 * .pi * t / period) }
        first = CGPoint(x: 0.47 + 0.17 * wave(29), y: 0.30 + 0.13 * wave(21))
        second = CGPoint(x: 0.79 - 0.24 * wave(37), y: 0.54 - 0.2 * wave(26))
        swell = CGPoint(x: 1 + 0.14 * wave(17), y: 1 + 0.2 * wave(19))
    }
}

/// Frosts a picture: filled into 240 × 135, blurred until nothing in it is left standing, leaned
/// towards its strongest colour, and held to the same dark as every other game's.
enum AmbientFrost {
    /// The art is blurred at this size, then scaled up to cover the screen with room to drift.
    static let small = CGSize(width: 240, height: 135)
    static let cover: CGFloat = 8.8
    private static let space = CGColorSpace(name: CGColorSpace.sRGB)!
    /// Blurred in the same encoded sRGB the screen's own blur works in, so the picture
    /// keeps the same light and dark as when it was blurred live.
    private static let context = CIContext(options: [.cacheIntermediates: false, .workingColorSpace: space, .outputColorSpace: space])

    static func frost(_ picture: CGImage) -> UIImage? {
        let size = small
        let input = CIImage(cgImage: picture)
        let w = input.extent.width, h = input.extent.height
        guard w > 0, h > 0 else { return nil }
        // Aspect fill, centred.
        let scale = max(size.width / w, size.height / h)
        let scaled = input.transformed(by: CGAffineTransform(scaleX: scale, y: scale))
        let dx = (scaled.extent.width - size.width) / 2 + scaled.extent.minX
        let dy = (scaled.extent.height - size.height) / 2 + scaled.extent.minY
        let target = CGRect(origin: .zero, size: size)
        let filled = scaled.transformed(by: CGAffineTransform(translationX: -dx, y: -dy)).cropped(to: target)
        // Any narrower, and what was in the picture is left standing there as blots.
        let blurred = filled.clampedToExtent().applyingGaussianBlur(sigma: 15).cropped(to: target)
        let count = Int(size.width) * Int(size.height)
        var sharp = [UInt8](repeating: 0, count: count * 4), soft = sharp
        let row = Int(size.width) * 4
        context.render(filled, toBitmap: &sharp, rowBytes: row, bounds: target, format: .RGBA8, colorSpace: space)
        context.render(blurred, toBitmap: &soft, rowBytes: row, bounds: target, format: .RGBA8, colorSpace: space)
        tone(&soft, hue: strongest(sharp))
        guard let data = CFDataCreate(nil, soft, soft.count), let provider = CGDataProvider(data: data),
              let out = CGImage(width: Int(size.width), height: Int(size.height), bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: row,
                                space: space, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
                                provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent) else { return nil }
        return UIImage(cgImage: out)
    }

    /// The strongest colour a picture has, at a brightness of one. Not the average: red beside
    /// green turns to mud when it is this soft.
    static func strongest(_ px: [UInt8]) -> SIMD3<Float> {
        // One part for each twelfth of the colour wheel, and one for what has hardly any colour.
        var parts = [SIMD4<Float>](repeating: .zero, count: 13)
        for n in stride(from: 0, to: px.count, by: 4) {
            let r = Float(px[n]) / 255, g = Float(px[n + 1]) / 255, b = Float(px[n + 2]) / 255
            let most = max(r, g, b), chroma = most - min(r, g, b)
            let weight: Float = chroma < 0.12 ? 0.02 : chroma * chroma
            var part = 12
            if chroma >= 0.12 {
                var hue: Float = most == r ? (g - b) / chroma : most == g ? (b - r) / chroma + 2 : (r - g) / chroma + 4
                if hue < 0 { hue += 6 }
                part = min(11, Int(hue * 2))
            }
            parts[part] += SIMD4(r, g, b, 1) * weight
        }
        let own = parts.max { $0.w < $1.w } ?? .zero
        let grey = 0.2126 * own.x + 0.7152 * own.y + 0.0722 * own.z
        guard grey > 0.0001 else { return SIMD3(repeating: 1) }
        return SIMD3(own.x, own.y, own.z) / grey
    }

    /// Leans every pixel towards one colour and holds the whole down to an even dark.
    static func tone(_ px: inout [UInt8], hue: SIMD3<Float>) {
        var planes = [SIMD3<Float>](repeating: .zero, count: px.count / 4)
        var levels = [Int](repeating: 0, count: 256)
        var sum: Float = 0
        for i in planes.indices {
            var v = SIMD3(Float(px[i * 4]), Float(px[i * 4 + 1]), Float(px[i * 4 + 2]))
            let grey = 0.2126 * v.x + 0.7152 * v.y + 0.0722 * v.z
            v += (grey * hue - v) * 0.8
            v = simd_max(SIMD3(repeating: 0), grey + (v - grey) * 0.72)
            planes[i] = v
            // One strong colour counts as bright whatever its grey says.
            let y = max(grey, 0.55 * v.max())
            sum += y
            levels[min(255, max(0, Int(y)))] += 1
        }
        // All but a tenth of it is darker than this.
        var high = 255, left = planes.count / 10
        while high > 0 {
            left -= levels[high]
            if left <= 0 { break }
            high -= 1
        }
        let mean = sum / Float(max(1, planes.count))
        let level = min(1, 66 / max(mean, 1), 96 / max(Float(high), 1))
        for i in planes.indices {
            let v = planes[i] * level
            px[i * 4] = UInt8(min(255, v.x.rounded()))
            px[i * 4 + 1] = UInt8(min(255, v.y.rounded()))
            px[i * 4 + 2] = UInt8(min(255, v.z.rounded()))
        }
    }
}

/// The frosted picture, covering its frame with room to drift, moved by Core Animation.
///
/// The drift is a Core Animation animation, so it runs on the system's render server and
/// costs the app nothing per frame; as a SwiftUI animation it stepped every layer on the main
/// thread sixty times a second, forever, behind every screen.
private struct AmbientDrift: UIViewRepresentable {
    let image: UIImage
    let drifting: Bool
    /// Stopped where it is. The screen is redrawn for as long as anything on it moves, seen
    /// or not.
    let held: Bool

    func makeUIView(context: Context) -> AmbientDriftView {
        let view = AmbientDriftView()
        view.show(image, drifting: drifting)
        view.hold(held)
        return view
    }

    func updateUIView(_ view: AmbientDriftView, context: Context) {
        view.show(image, drifting: drifting)
        view.hold(held)
    }
}

final class AmbientDriftView: UIView {
    private let art = UIImageView()
    private var drifting = false
    private static let key = "drift"
    /// The ends of the drift, as the SwiftUI version had them: scale 1 nudged right and up,
    /// and scale 1.07 nudged left and down.
    private static let from = CATransform3DMakeTranslation(36, -14, 0)
    private static let to = CATransform3DConcat(CATransform3DMakeScale(1.07, 1.07, 1), CATransform3DMakeTranslation(-36, 14, 0))

    override init(frame: CGRect) {
        super.init(frame: frame)
        clipsToBounds = true
        isUserInteractionEnabled = false
        art.contentMode = .scaleAspectFill
        art.clipsToBounds = true
        art.layer.transform = Self.from
        addSubview(art)
        // The system takes running animations off layers when the app goes to the
        // background; start the drift again on the way back.
        NotificationCenter.default.addObserver(self, selector: #selector(resume),
                                               name: UIApplication.willEnterForegroundNotification, object: nil)
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }

    func show(_ image: UIImage, drifting: Bool) {
        if art.image !== image { art.image = image }
        guard drifting != self.drifting else { return }
        self.drifting = drifting
        if drifting { start() } else { art.layer.removeAnimation(forKey: Self.key) }
    }

    /// Freezes the drift where it is, or carries on from there.
    func hold(_ hold: Bool) {
        let layer = art.layer
        guard hold != (layer.speed == 0) else { return }
        if hold {
            let now = layer.convertTime(CACurrentMediaTime(), from: nil)
            layer.speed = 0
            layer.timeOffset = now
        } else {
            let stopped = layer.timeOffset
            layer.speed = 1
            layer.timeOffset = 0
            layer.beginTime = 0
            layer.beginTime = layer.convertTime(CACurrentMediaTime(), from: nil) - stopped
        }
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let small = AmbientFrost.small, cover = AmbientFrost.cover
        art.bounds = CGRect(x: 0, y: 0, width: small.width * cover, height: small.height * cover)
        art.center = CGPoint(x: bounds.midX, y: bounds.midY)
        start()
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        if window != nil { start() }
    }

    @objc private func resume() { start() }

    /// Starts the drift unless it is already running.
    private func start() {
        guard drifting, window != nil, art.layer.animation(forKey: Self.key) == nil else { return }
        let a = CABasicAnimation(keyPath: "transform")
        a.fromValue = NSValue(caTransform3D: Self.from)
        a.toValue = NSValue(caTransform3D: Self.to)
        // One slow breath across half a minute, back and forth: there, but never something
        // the eye follows.
        a.duration = 28
        a.autoreverses = true
        a.repeatCount = .infinity
        a.timingFunction = CAMediaTimingFunction(name: .easeInEaseOut)
        a.isRemovedOnCompletion = false
        art.layer.add(a, forKey: Self.key)
    }
}
