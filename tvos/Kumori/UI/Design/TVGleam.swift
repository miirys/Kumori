import SwiftUI

// The light in an edge: two of it, always across from each other, on whatever has focus and on
// the tab that is open. They come in at two opposite corners and pass each other along the long
// sides, one over the top and one under the foot, to rest in the other two. Let go of, they go
// on a little that way while they fade.

/// Where the two lights are and how strong, on two springs that chase one another, so they set
/// off as softly as they land.
final class GleamLight {
    private(set) var amount = MotionSpring(0, 0.46, 1)
    private var lead = MotionSpring(0, 1.1, 1)
    private var follow = MotionSpring(0, 1.1, 1)
    private var last: Date?

    var head: CGFloat { follow.x }
    /// How fast it goes, up to 1, and less than 0 the other way round.
    var run: CGFloat {
        let t = min(1, abs(follow.v) / 0.2)
        return (follow.v < 0 ? -1 : 1) * t * t * (3 - 2 * t)
    }
    var resting: Bool { amount.resting && lead.resting && follow.resting }

    /// Comes up at two corners and goes to the other two, or goes out.
    func light(_ on: Bool, size: CGSize, radius: CGFloat, quickly: Bool = false, reduced: Bool) {
        amount.set(reduced ? 0.09 : quickly ? 0.14 : 0.46, 1)
        amount.target = on ? 1 : 0
        pace(on ? 1.1 : 0.7)
        last = nil
        let rest = Self.corner(size: size, radius: radius, right: false)
        guard on else {
            if !reduced { lead.target = follow.x - 0.05 }
            return
        }
        if reduced { put(rest); return }
        if amount.x < 0.03 {
            let from = Self.corner(size: size, radius: radius, right: true)
            put(rest + (from - rest) - (from - rest).rounded(.down))
            lead.target = rest
        } else {
            // One that is not gone yet runs on from where it is. The same place comes round
            // every half, since there are two of them.
            lead.target = rest + ((follow.x - rest) * 2).rounded() / 2
        }
    }

    /// There from the first frame, at rest.
    func settle(on: Bool, size: CGSize, radius: CGFloat) {
        amount.snap(on ? 1 : 0)
        put(Self.corner(size: size, radius: radius, right: false))
    }

    /// For one that is always lit: the two go on and change places.
    func swap(_ way: CGFloat, size: CGSize, radius: CGFloat) {
        let rest = Self.corner(size: size, radius: radius, right: false)
        pace(1.1)
        last = nil
        let on = follow.x + 0.3 * follow.v * lead.response
        lead.target = rest + (((on - rest) * 2).rounded() + way) / 2
    }

    func step(to date: Date) {
        let dt = last.map { date.timeIntervalSince($0) } ?? 1.0 / 60
        last = date
        guard dt > 0 else { return }
        let t = CGFloat(min(dt, 1.0 / 20))
        amount.step(t)
        lead.step(t)
        follow.target = lead.x
        follow.step(t)
        amount.settle(); lead.settle(); follow.settle()
    }

    private func pace(_ r: CGFloat) { lead.set(r, 1); follow.set(r, 1) }
    private func put(_ at: CGFloat) { lead.snap(at); follow.snap(at) }

    /// How far round the edge, in rounds clockwise from the middle of the top, an upper corner
    /// is. The shader counts the same way.
    static func corner(size: CGSize, radius: CGFloat, right: Bool) -> CGFloat {
        let r = min(radius, size.width / 2, size.height / 2)
        let wide = size.width / 2 - r, tall = size.height / 2 - r
        let bow = r * .pi / 2, quarter = wide + tall + bow
        guard quarter > 0 else { return 0 }
        let l = wide + bow / 2
        return (right ? l : 4 * quarter - l) / (4 * quarter)
    }
}

/// The lights in the edge of what this lies over. Nothing is drawn while it is out, and nothing
/// is worked out while it rests.
struct TVGleam: View {
    let lit: Bool
    let radius: CGFloat
    /// It goes at once, because its page is growing out of it.
    var sudden = false
    /// Changes to pass the lights round, on something that stays lit.
    var place = 0

    @Environment(\.tvReduceMotion) private var reduced
    @State private var light = GleamLight()
    @State private var moving = false
    @State private var size = CGSize.zero

    /// No rounder than what it lies on.
    private var round: CGFloat { min(radius, size.width / 2, size.height / 2) }

    var body: some View {
        ZStack {
            if (lit || moving), size.width > 0 {
                TimelineView(.animation(minimumInterval: nil, paused: !moving)) { context in
                    edge(context.date)
                }
            } else {
                Color.clear
            }
        }
        .onGeometryChange(for: CGSize.self) { $0.size } action: { now in
            let first = size == .zero
            size = now
            if first, lit {
                if place != 0 || reduced { light.settle(on: true, size: now, radius: min(radius, now.width / 2, now.height / 2)) } else { start(true) }
            }
        }
        .onChange(of: lit) { _, now in start(now) }
        .onChange(of: place) { was, now in
            guard lit, !reduced, size.width > 0 else { return }
            light.swap(now > was ? 1 : -1, size: size, radius: round)
            moving = true
        }
        .allowsHitTesting(false)
        .accessibilityHidden(true)
    }

    private func start(_ on: Bool) {
        guard size.width > 0 else { return }
        light.light(on, size: size, radius: round, quickly: sudden, reduced: reduced)
        moving = true
    }

    private func edge(_ now: Date) -> some View {
        if moving { light.step(to: now) }
        let done = light.resting
        return Rectangle()
            .fill(Color.white)
            .colorEffect(ShaderLibrary.kumoriGleam(.float2(size), .float(round),
                                                   .float(light.amount.x), .float(light.head), .float(light.run)))
            .onChange(of: now) { _, _ in if done, moving { moving = false } }
    }
}

enum TVShaders {
    /// Compiles Kumori's shaders in the background at launch. Left to first use, SwiftUI compiles
    /// them on the main thread as they come up, which holds the screen for a fraction of a second.
    static func prewarm() {
        guard #available(tvOS 18.0, *) else { return }
        Task.detached(priority: .userInitiated) {
            let size = CGSize(width: 410, height: 231)
            try? await ShaderLibrary.kumoriGleam(.float2(size), .float(16), .float(0), .float(0), .float(0)).compile(as: .colorEffect)
            try? await ShaderLibrary.kumoriAmbient(.float2(size), .float4(0, 0, 0, 0), .float2(CGSize(width: 1, height: 1))).compile(as: .colorEffect)
        }
    }
}
