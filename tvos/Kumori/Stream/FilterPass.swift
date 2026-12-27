import CoreVideo
import Foundation
import Metal
import os

/// Puts the filters on a decoded picture before it goes to the screen. The picture comes back in a
/// buffer of the same format, so the layer, the pacing and the TV's mode are the same with and
/// without filters. While no filter is in use none of this runs.
final class FilterPass: @unchecked Sendable {
    enum Trouble: Equatable {
        /// This picture's format, or this Apple TV, can't be drawn with filters.
        case unable
        /// Drawing takes longer than the frames leave room for.
        case slow
    }

    /// Called on the main thread when what stands in the way changes.
    var onTrouble: ((Trouble?) -> Void)?

    /// Laid out as `Numbers` in PictureFilters.metal.
    private struct Numbers {
        typealias Four = SIMD4<Float>
        var level = Four(), store = Four(), steps = Four(), toRgb = Four(), grey = Four()
        var edges: Four, wide: Four, tilt: Four, tone: Four, colour: Four, mixR: Four, mixG: Four, mixB: Four, shade: Four
        var shape = Four()

        init(_ f: FilterNumbers) {
            (edges, wide, tilt, tone, colour) = (f.edges, f.wide, f.tilt, f.tone, f.colour)
            (mixR, mixG, mixB, shade) = (f.mixR, f.mixG, f.mixB, f.shade)
        }
    }

    /// Laid out as `Spread` in PictureFilters.metal.
    private struct Spread {
        var reach: SIMD2<Float>
        var kind: SIMD2<Float>
    }

    private struct Kit {
        let queue: MTLCommandQueue
        let filters, small, spread: MTLComputePipelineState
        let cache: CVMetalTextureCache
        let black: MTLTexture
    }

    /// The small pictures, by what part of the picture's size they are.
    private enum Small: Int, CaseIterable {
        case near, lines, around, far, glowOne, glowTwo
        var part: Int { self == .near ? 4 : self == .glowOne || self == .glowTwo ? 16 : 8 }
    }

    private static let log = Logger(subsystem: "app.kumori.tv", category: "filters")
    /// More than this waiting for the graphics chip is delay that would stay.
    private static let mostWaiting = 2

    private let lock = NSLock()
    private var wanted: FilterNumbers?
    private var kit: Kit?
    private var preparing = false
    private var trouble: Trouble?
    private var waiting = 0
    private var seed: Float = 0
    /// Frames drawn and left out in the current stretch, to tell whether it keeps up.
    private var drawn = 0
    private var skipped = 0
    // Only used by the thread that brings the frames.
    private var pool: CVPixelBufferPool?
    private var poolKey: [Int] = []
    private var smalls: [Small: MTLTexture] = [:]
    private var smallsFor: [Int] = []

    /// What to draw with, nil for nothing at all.
    func use(_ numbers: FilterNumbers?) {
        lock.lock()
        let was = wanted
        wanted = numbers.flatMap { $0.any ? $0 : nil }
        if was == nil || wanted == nil { drawn = 0; skipped = 0 }
        let cleared = wanted == nil && trouble == .slow
        lock.unlock()
        if wanted != nil { prepare() }
        if cleared { say(nil) }
    }

    /// Makes what drawing needs, away from the main thread, before the first filter is used.
    func prepare() {
        lock.lock()
        let start = kit == nil && !preparing
        if start { preparing = true }
        lock.unlock()
        guard start else { return }
        DispatchQueue.global(qos: .userInitiated).async { [self] in
            let made = Self.make()
            lock.lock()
            kit = made
            lock.unlock()
            if made == nil { say(.unable) }
        }
    }

    /// For tests: waits until it can draw. False where it never will.
    func ready() -> Bool {
        lock.lock()
        defer { lock.unlock() }
        if kit == nil { kit = Self.make() }
        preparing = true
        return kit != nil
    }

    private static func make() -> Kit? {
        guard let device = MTLCreateSystemDefaultDevice(), let queue = device.makeCommandQueue(), let library = device.makeDefaultLibrary() else { return nil }
        func pipeline(_ name: String) -> MTLComputePipelineState? {
            guard let f = library.makeFunction(name: name) else { return nil }
            do { return try device.makeComputePipelineState(function: f) } catch {
                log.error("no \(name, privacy: .public): \(error.localizedDescription, privacy: .public)")
                return nil
            }
        }
        var cache: CVMetalTextureCache?
        let usage = MTLTextureUsage([.shaderRead, .shaderWrite]).rawValue
        CVMetalTextureCacheCreate(nil, nil, device, [kCVMetalTextureUsage as String: usage] as CFDictionary, &cache)
        let one = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba16Float, width: 1, height: 1, mipmapped: false)
        guard let filters = pipeline("pictureFilters"), let small = pipeline("pictureSmall"), let spread = pipeline("pictureSpread"),
              let cache, let black = device.makeTexture(descriptor: one) else { return nil }
        return Kit(queue: queue, filters: filters, small: small, spread: spread, cache: cache, black: black)
    }

    enum Outcome {
        /// Nothing is in use, or it can't be drawn: show the picture as it is.
        case asItIs
        /// It comes to `done` when it is drawn.
        case drawing
        /// Too many are waiting already. Leave this one out.
        case leftOut
    }

    /// Draws `pixels` with the filters in use. `done` is called on one of Metal's threads, with
    /// the picture as it came when drawing failed.
    func draw(_ pixels: CVPixelBuffer, done: @escaping (CVPixelBuffer) -> Void) -> Outcome {
        lock.lock()
        guard let wanted, let kit else { lock.unlock(); return .asItIs }
        guard waiting < Self.mostWaiting else {
            skipped += 1
            let slow = judged()
            lock.unlock()
            if let slow { say(slow ? .slow : nil) }
            return .leftOut
        }
        if wanted.shade.z > 0 { seed = (seed + 17.3).truncatingRemainder(dividingBy: 1000) }
        let grain = seed
        lock.unlock()

        guard let format = Format(pixels), let out = buffer(like: pixels) else {
            say(.unable)
            return .asItIs
        }
        let width = CVPixelBufferGetWidth(pixels), height = CVPixelBufferGetHeight(pixels)
        var n = Numbers(wanted)
        format.fill(&n.level, &n.store, &n.steps, &n.toRgb, &n.grey)
        n.shape = SIMD4(Float(width), Float(height), grain, 0)

        var held: [CVMetalTexture] = []
        func plane(_ b: CVPixelBuffer, _ i: Int) -> MTLTexture? {
            var t: CVMetalTexture?
            CVMetalTextureCacheCreateTextureFromImage(nil, kit.cache, b, nil, i == 0 ? format.luma : format.chroma,
                                                      CVPixelBufferGetWidthOfPlane(b, i), CVPixelBufferGetHeightOfPlane(b, i), i, &t)
            guard let t else { return nil }
            held.append(t)
            return CVMetalTextureGetTexture(t)
        }
        guard let luma = plane(pixels, 0), let chroma = plane(pixels, 1), let lumaOut = plane(out, 0), let chromaOut = plane(out, 1),
              let commands = kit.queue.makeCommandBuffer(), let encoder = commands.makeComputeCommandEncoder() else {
            say(.unable)
            return .asItIs
        }
        CVBufferPropagateAttachments(pixels, out)

        func run(_ p: MTLComputePipelineState, _ textures: [MTLTexture], width: Int, height: Int) {
            encoder.setComputePipelineState(p)
            encoder.setTextures(textures, range: 0..<textures.count)
            encoder.setBytes(&n, length: MemoryLayout<Numbers>.stride, index: 0)
            let w = p.threadExecutionWidth
            let h = max(1, p.maxTotalThreadsPerThreadgroup / w)
            // Whole groups: the first Apple TV 4K can't cut off the last one at the edge.
            encoder.dispatchThreadgroups(MTLSize(width: (width + w - 1) / w, height: (height + h - 1) / h, depth: 1),
                                         threadsPerThreadgroup: MTLSize(width: w, height: h, depth: 1))
        }
        func spread(_ from: Small, _ to: Small, _ kind: Float) {
            guard let a = small(from, width, height, kit), let b = small(to, width, height, kit) else { return }
            let same = from.part == to.part
            var s = Spread(reach: same ? SIMD2(0.5, 2.5) : SIMD2(1, 3), kind: SIMD2(kind, 0))
            encoder.setBytes(&s, length: MemoryLayout<Spread>.stride, index: 1)
            run(kit.spread, [a, b], width: b.width, height: b.height)
        }
        if wanted.needsSoft || wanted.needsGlow || wanted.needsBlur, let near = small(.near, width, height, kit) {
            run(kit.small, [luma, chroma, near], width: near.width, height: near.height)
            if wanted.needsSoft { spread(.near, .lines, 1); spread(.lines, .around, 0) }
            if wanted.needsBlur { spread(.near, .far, 0) }
            if wanted.needsGlow { spread(.near, .glowOne, 2); spread(.glowOne, .glowTwo, 0); spread(.glowTwo, .glowOne, 0) }
        }
        func made(_ s: Small, _ needed: Bool) -> MTLTexture { needed ? smalls[s] ?? kit.black : kit.black }
        run(kit.filters, [luma, chroma, made(.around, wanted.needsSoft), made(.glowOne, wanted.needsGlow),
                          made(.near, wanted.needsBlur), made(.far, wanted.needsBlur), lumaOut, chromaOut],
            width: chromaOut.width, height: chromaOut.height)
        encoder.endEncoding()

        lock.lock()
        waiting += 1
        lock.unlock()
        commands.addCompletedHandler { [self] c in
            // The planes must stay until the graphics chip has finished with them.
            withExtendedLifetime(held) {}
            lock.lock()
            waiting -= 1
            drawn += 1
            let slow = judged()
            lock.unlock()
            if let slow { say(slow ? .slow : nil) }
            if let e = c.error { Self.log.error("filters: \(e.localizedDescription, privacy: .public)") }
            done(c.error == nil ? out : pixels)
        }
        commands.commit()
        return .drawing
    }

    /// Every few seconds of frames: whether more than one in fifty had to be left out. Nil in
    /// between. Called with the lock held.
    private func judged() -> Bool? {
        guard drawn + skipped >= 300 else { return nil }
        let slow = skipped * 50 > drawn + skipped
        drawn = 0
        skipped = 0
        return slow
    }

    private func say(_ now: Trouble?) {
        lock.lock()
        let changed = trouble != now
        trouble = now
        lock.unlock()
        guard changed else { return }
        if let now { Self.log.notice("filters: \(String(describing: now), privacy: .public)") }
        DispatchQueue.main.async { self.onTrouble?(now) }
    }

    private func small(_ s: Small, _ width: Int, _ height: Int, _ kit: Kit) -> MTLTexture? {
        if smallsFor != [width, height] { smalls = [:]; smallsFor = [width, height] }
        if let t = smalls[s] { return t }
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba16Float, width: (width + s.part - 1) / s.part,
                                                         height: (height + s.part - 1) / s.part, mipmapped: false)
        d.usage = [.shaderRead, .shaderWrite]
        d.storageMode = .private
        smalls[s] = kit.queue.device.makeTexture(descriptor: d)
        return smalls[s]
    }

    private func buffer(like pixels: CVPixelBuffer) -> CVPixelBuffer? {
        let key = [CVPixelBufferGetWidth(pixels), CVPixelBufferGetHeight(pixels), Int(CVPixelBufferGetPixelFormatType(pixels))]
        if pool == nil || key != poolKey {
            let attrs: [String: Any] = [
                kCVPixelBufferWidthKey as String: key[0], kCVPixelBufferHeightKey as String: key[1],
                kCVPixelBufferPixelFormatTypeKey as String: key[2],
                kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](),
                kCVPixelBufferMetalCompatibilityKey as String: true,
            ]
            pool = nil
            CVPixelBufferPoolCreate(nil, nil, attrs as CFDictionary, &pool)
            poolKey = key
        }
        guard let pool else { return nil }
        var out: CVPixelBuffer?
        CVPixelBufferPoolCreatePixelBuffer(nil, pool, &out)
        return out
    }

    /// How a decoder's picture is stored, for the formats that can be read and written here.
    private struct Format {
        let luma, chroma: MTLPixelFormat
        let ten, full: Bool
        let kr, kb: Float

        init?(_ pixels: CVPixelBuffer) {
            switch CVPixelBufferGetPixelFormatType(pixels) {
            case kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange: (ten, full) = (false, false)
            case kCVPixelFormatType_420YpCbCr8BiPlanarFullRange: (ten, full) = (false, true)
            case kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange: (ten, full) = (true, false)
            case kCVPixelFormatType_420YpCbCr10BiPlanarFullRange: (ten, full) = (true, true)
            default: return nil
            }
            luma = ten ? .r16Unorm : .r8Unorm
            chroma = ten ? .rg16Unorm : .rg8Unorm
            let matrix = CVBufferCopyAttachment(pixels, kCVImageBufferYCbCrMatrixKey, nil) as? String
            if matrix == kCVImageBufferYCbCrMatrix_ITU_R_601_4 as String {
                (kr, kb) = (0.299, 0.114)
            } else if matrix == kCVImageBufferYCbCrMatrix_ITU_R_2020 as String {
                (kr, kb) = (0.2627, 0.0593)
            } else {
                (kr, kb) = (0.2126, 0.0722)
            }
        }

        func fill(_ level: inout SIMD4<Float>, _ store: inout SIMD4<Float>, _ steps: inout SIMD4<Float>,
                  _ toRgb: inout SIMD4<Float>, _ grey: inout SIMD4<Float>) {
            let k: Float = ten ? 4 : 1
            let most: Float = ten ? 1023 : 255
            // Ten bits are kept in the upper ten of sixteen.
            let step: Float = ten ? 64.0 / 65535 : 1.0 / 255
            let yRange = full ? most : 219 * k, yFrom = full ? 0 : 16 * k
            let cRange = full ? most : 224 * k, cFrom = 128 * k
            level = SIMD4(1 / (step * yRange), -yFrom / yRange, 1 / (step * cRange), -cFrom / cRange)
            store = SIMD4(yRange, yFrom, cRange, cFrom)
            steps = SIMD4(step, most, 1 / most, 1 / most)
            let kg = 1 - kr - kb
            toRgb = SIMD4(2 * (1 - kr), -2 * kb * (1 - kb) / kg, -2 * kr * (1 - kr) / kg, 2 * (1 - kb))
            grey = SIMD4(kr, kg, kb, 0)
        }
    }
}
