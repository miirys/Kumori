import ImageIO
import SwiftUI
import UIKit

/// Games' own logos, made ready to lie on their art: cut to what is drawn, dark lettering
/// turned white. Each is worked out once, off the main thread, and kept.
final class TVLogos: @unchecked Sendable {
    static let shared = TVLogos()
    private let images = NSCache<NSURL, UIImage>()
    private let lock = NSLock()
    private var making: [URL: Task<UIImage?, Never>] = [:]
    /// Pictures that turned out not to be a logo, so the title is there at once next time.
    private var unusable: Set<URL> = []

    private init() {
        images.totalCostLimit = 48 * 1024 * 1024
        NotificationCenter.default.addObserver(forName: UIApplication.didReceiveMemoryWarningNotification,
                                               object: nil, queue: nil) { [images] _ in images.removeAllObjects() }
    }

    func image(_ url: URL) -> UIImage? { images.object(forKey: url as NSURL) }

    /// Known to have no logo in it.
    func isUnusable(_ url: URL) -> Bool { lock.withLock { unusable.contains(url) } }

    /// The logo, or nil when it couldn't be loaded or isn't one.
    func load(_ url: URL) async -> UIImage? {
        if let hit = image(url) { return hit }
        if isUnusable(url) { return nil }
        let task: Task<UIImage?, Never> = lock.withLock {
            if let running = making[url] { return running }
            let t = Task.detached(priority: .userInitiated) { [self] in await make(url) }
            making[url] = t
            return t
        }
        let ready = await task.value
        lock.withLock { making[url] = nil }
        return ready
    }

    private func make(_ url: URL) async -> UIImage? {
        guard let picture = await picture(url) else { return nil }
        guard let clean = LogoInk.clean(picture) else {
            lock.withLock { _ = unusable.insert(url) }
            return nil
        }
        let ready = UIImage(cgImage: clean)
        images.setObject(ready, forKey: url as NSURL, cost: TVImageCache.cost(ready))
        return ready
    }

    private func picture(_ url: URL) async -> CGImage? {
        #if DEBUG
        if url.scheme == "fixture" { return await Self.drawn(url) }
        #endif
        guard let data = await TVImageCache.shared.bytes(url),
              let source = CGImageSourceCreateWithData(data as CFData, [kCGImageSourceShouldCache: false] as CFDictionary) else { return nil }
        return CGImageSourceCreateThumbnailAtIndex(source, 0, [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceThumbnailMaxPixelSize: 640,
        ] as CFDictionary)
    }

    #if DEBUG
    /// `fixture://logo/<seed>?title=<title>`: the title set as a logo.
    @MainActor private static func drawn(_ url: URL) -> CGImage? {
        let title = URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems?.first { $0.name == "title" }?.value ?? ""
        let renderer = ImageRenderer(content: GeneratedLogo(seed: Int(url.lastPathComponent) ?? 0, title: title))
        renderer.proposedSize = ProposedViewSize(width: 600, height: nil)
        renderer.scale = 1
        renderer.isOpaque = false
        return renderer.cgImage
    }
    #endif
}

/// What is done to a logo before it is shown. Cut to what is drawn, so that all of them can be
/// lined up. Dark lettering is meant for a white box and is turned white for dark art; the dark
/// edge or plate behind bright lettering stays, and so does every colour. A dim logo is held up
/// a little.
enum LogoInk {
    static func clean(_ picture: CGImage) -> CGImage? {
        switch picture.alphaInfo {
        case .none, .noneSkipFirst, .noneSkipLast: return nil
        default: break
        }
        let w = picture.width, h = picture.height
        guard w > 0, h > 0, w * h < 4_000_000, let space = CGColorSpace(name: CGColorSpace.sRGB),
              let context = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: space,
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue),
              let raw = context.data else { return nil }
        context.draw(picture, in: CGRect(x: 0, y: 0, width: w, height: h))
        guard let box = ink(raw.assumingMemoryBound(to: UInt8.self), w, h) else { return nil }
        return context.makeImage()?.cropping(to: box)
    }

    /// Works on the pixels in place (red, green, blue, alpha, multiplied by the alpha) and
    /// returns what is drawn on, or nil when the picture is not a logo.
    static func ink(_ px: UnsafeMutablePointer<UInt8>, _ w: Int, _ h: Int) -> CGRect? {
        let count = w * h
        // The colours as they are without their alpha.
        for n in 0..<count {
            let a = Int(px[n * 4 + 3])
            guard a > 0, a < 255 else { continue }
            for k in 0..<3 { px[n * 4 + k] = UInt8(min(255, (Int(px[n * 4 + k]) * 255 + a / 2) / a)) }
        }
        func most(_ n: Int) -> Int { Int(max(px[n * 4], px[n * 4 + 1], px[n * 4 + 2])) }
        func least(_ n: Int) -> Int { Int(min(px[n * 4], px[n * 4 + 1], px[n * 4 + 2])) }

        var left = w, top = h, right = -1, bottom = -1
        var drawn = 0, solid = 0
        var dark = [UInt8](repeating: 0, count: count), bright = [Bool](repeating: false, count: count)
        for y in 0..<h {
            for x in 0..<w {
                let n = y * w + x, a = Int(px[n * 4 + 3])
                if a < 24 { continue }
                left = min(left, x); right = max(right, x)
                top = min(top, y); bottom = max(bottom, y)
                drawn += a
                if a < 110 { continue }
                solid += 1
                dark[n] = most(n) < 96 && most(n) - least(n) < 52 ? 1 : 0
                bright[n] = most(n) >= 165
            }
        }
        // A picture with a full background is not a logo.
        guard right >= left, Double(drawn) <= 0.97 * 255 * Double(count) else { return nil }

        // Every dark shape by itself: lettering has nothing bright along its edge, an outline does.
        let reach = 3
        func beside(_ x: Int, _ y: Int) -> Bool {
            for v in max(0, y - reach)...min(h - 1, y + reach) {
                for u in max(0, x - reach)...min(w - 1, x + reach) where bright[v * w + u] { return true }
            }
            return false
        }
        var turn = [Bool](repeating: false, count: count)
        var turned = 0, plated = 0
        var shape: [Int] = []
        for first in 0..<count where dark[first] == 1 {
            shape.removeAll(keepingCapacity: true)
            shape.append(first)
            dark[first] = 2
            var rim = 0, lit = 0, k = 0
            while k < shape.count {
                let x = shape[k] % w, y = shape[k] / w
                var edge = false
                for (dx, dy) in [(1, 0), (-1, 0), (0, 1), (0, -1)] {
                    let u = x + dx, v = y + dy
                    guard u >= 0, v >= 0, u < w, v < h else { continue }
                    let n = v * w + u
                    if dark[n] == 0 { edge = true }
                    if dark[n] == 1 { dark[n] = 2; shape.append(n) }
                }
                if edge { rim += 1; if beside(x, y) { lit += 1 } }
                k += 1
            }
            plated += shape.count
            if shape.count < 30 || Double(lit) > 0.3 * Double(rim) { continue }
            for n in shape { turn[n] = true }
            turned += shape.count
        }
        let turns = Double(turned) > 0.08 * Double(solid)
        if turns {
            for y in top...bottom {
                for x in left...right {
                    // Its soft edge goes with it.
                    var near = 0
                    for v in max(0, y - 1)...min(h - 1, y + 1) {
                        for u in max(0, x - 1)...min(w - 1, x + 1) where turn[v * w + u] { near += 1 }
                    }
                    if near == 0 { continue }
                    let n = y * w + x
                    let t = min(1, Double(near) / 3) * min(1, max(0, Double(150 - most(n)) / 50))
                    for k in 0..<3 {
                        let v = Double(px[n * 4 + k])
                        px[n * 4 + k] = UInt8(max(0, min(255, (v + (min(255, 275 - v) - v) * t).rounded())))
                    }
                }
            }
        }

        // Dark lettering on a plate of its own reads by the plate, so there it is the plate
        // that counts.
        let plate = !turns && Double(plated) > 0.2 * Double(solid)
        var light = 0.0, weight = 0.0
        for y in top...bottom {
            for x in left...right {
                let n = y * w + x
                if plate && dark[n] != 0 { continue }
                light += Double(px[n * 4 + 3]) * Double(most(n))
                weight += Double(px[n * 4 + 3])
            }
        }
        let lift = min(plate ? 1.8 : 1.45, max(1, (plate ? 225 : 165) * weight / max(light, 1)))
        for n in 0..<count {
            let a = Int(px[n * 4 + 3])
            let k = lift > 1.02 && !(plate && dark[n] != 0) ? min(lift, 255 / Double(max(most(n), 1))) : 1
            for i in 0..<3 {
                let v = min(255, Double(px[n * 4 + i]) * k)
                px[n * 4 + i] = UInt8((v * Double(a) / 255).rounded())
            }
        }
        return CGRect(x: left, y: top, width: right - left + 1, height: bottom - top + 1)
    }
}
