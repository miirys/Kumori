import SwiftUI

/// The opening. Kumori means cloudy: the mark gathers out of a bank of cloud, stays while the
/// cloud goes by, and the cloud parts over the page, which is already there under it. Nothing
/// goes to black. It takes as long as signing in and reading the library take, and a second at
/// the least.
struct Splash: View {
    /// There is a page under it, with nothing more to wait for.
    let done: Bool
    /// It has parted.
    let gone: () -> Void

    @Environment(\.tvReduceMotion) private var reduced
    @State private var clock = SplashClock()
    @State private var leaving = false
    @State private var late = false
    /// With Reduce Motion it is a still picture that fades.
    @State private var there = true

    /// How long the mark takes to gather and be read.
    private static let least = 1.25

    var body: some View {
        TimelineView(.animation(minimumInterval: nil, paused: reduced)) { context in
            picture(reduced ? (3, 0) : clock.step(to: context.date, leaving: leaving))
        }
        .overlay {
            Text("Still connecting")
                .font(TVType.callout)
                .foregroundStyle(TVColor.secondary)
                .offset(y: 130)
                .opacity(late && !leaving ? 1 : 0)
                .animation(.easeOut(duration: reduced ? 0.1 : 0.6), value: late && !leaving)
                .accessibilityHidden(true)
        }
        .opacity(there ? 1 : 0)
        .ignoresSafeArea()
        .allowsHitTesting(false)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(late ? "Still connecting" : "Kumori")
        // Again when Reduce Motion changes meanwhile: the clock this waits for stands still with it.
        .task(id: [done, reduced]) {
            guard done else { return }
            // The page is made in these moments. Making it holds the main thread, which only
            // shows while something moves fast.
            let left = reduced ? 0.4 : max(0.3, Self.least - clock.seconds)
            try? await Task.sleep(for: .seconds(left))
            guard !Task.isCancelled else { return }
            if reduced {
                withAnimation(TVMotion.reducedFade) { there = false }
                try? await Task.sleep(for: .milliseconds(150))
            } else {
                leaving = true
                while clock.leave < 1, !Task.isCancelled { try? await Task.sleep(for: .milliseconds(30)) }
            }
            if !Task.isCancelled { gone() }
        }
        .task {
            try? await Task.sleep(for: .seconds(8))
            if !Task.isCancelled { late = true }
        }
    }

    private func picture(_ at: (seconds: Double, leave: Double)) -> some View {
        ZStack {
            GeometryReader { geo in
                Rectangle()
                    .fill(Color.black)
                    .colorEffect(ShaderLibrary.kumoriCloud(.float2(geo.size), .float(at.seconds), .float(at.leave), .image(Image("Cloud"))))
            }
            word(at)
        }
    }

    /// The mark gathers where the cloud is thick first, and goes from there first.
    private func word(_ at: (seconds: Double, leave: Double)) -> some View {
        let size = CGSize(width: 620, height: 620 * 224 / 934)
        let come = min(1, max(0, (at.seconds - 0.1) / 0.8)), go = min(1, at.leave * 1.7)
        let loose = max(pow(1 - come, 1.7), go * go)
        return Image("Wordmark")
            .resizable()
            .scaledToFit()
            .frame(width: size.width)
            .padding(60)
            .blur(radius: 20 * loose)
            .colorEffect(ShaderLibrary.kumoriGather(.float(come), .float(go), .float(at.seconds)))
            .scaleEffect(1 + 0.1 * at.leave)
    }

    static func prewarm() {
        guard #available(tvOS 18.0, *) else { return }
        Task.detached(priority: .userInitiated) {
            try? await ShaderLibrary.kumoriCloud(.float2(TVTokens.stage), .float(0), .float(0), .image(Image("Cloud"))).compile(as: .colorEffect)
            try? await ShaderLibrary.kumoriGather(.float(0), .float(0), .float(0)).compile(as: .colorEffect)
        }
    }
}

/// Seconds since the first frame, and how far it has parted, from 0 to 1. A frame that ran long
/// moves it by a little only, so making the page under it never makes it jump.
private final class SplashClock {
    private(set) var seconds: Double = 0
    private(set) var leave: Double = 0
    private var last: Date?

    func step(to now: Date, leaving: Bool) -> (seconds: Double, leave: Double) {
        let dt = min(1.0 / 20, max(0, last.map { now.timeIntervalSince($0) } ?? 0))
        last = now
        seconds += dt
        if leaving { leave = min(1, leave + dt / 0.95) }
        return (seconds, leave)
    }
}
