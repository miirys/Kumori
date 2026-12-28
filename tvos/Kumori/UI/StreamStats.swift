import SwiftUI

/// The stream's measurements, in the corner chosen in Settings: a line of three, or a short list
/// to read from the name across to its value. The same as the PC app's, in sizes for a sofa.
/// They lie on one piece of glass that comes in over the edge of the screen and changes between
/// its two sizes without going away. A value turns amber, then red, only when it is bad enough to feel, and then one sentence
/// says what that means. A number that hasn't arrived is two dashes, never a zero.
struct StreamStatsPanel: View {
    @EnvironmentObject private var player: Player
    @EnvironmentObject private var settings: Settings
    @ObservedObject private var link = KumoriLink.shared
    @Environment(\.tvReduceMotion) private var reduced

    private var s: StreamStats { player.stats }
    private var target: Int { s.targetFps ?? player.playing?.fps ?? settings.mode.fps }

    private var trouble: StreamTrouble {
        StreamTrouble(rttMs: s.rttMs, lossPct: s.lossPct, decodeMs: s.decodeMs, shortfall: player.belowTarget.map {
            FrameHealth.words($0, target: target, shown: s.shownFps, decoded: s.decodedFps, refresh: s.refreshHz)
        })
    }

    /// The size of each of the two, as measured.
    @State private var lineWidth: CGFloat = 230
    @State private var listHeight: CGFloat = 420

    var body: some View {
        let t = trouble, large = settings.statsDetailed
        // The menu covers the left side.
        let left = settings.statsCorner.left && !player.menuOpen, low = settings.statsCorner.low
        // What DLSS has to say is longer.
        let full: CGFloat = player.dlss.isEmpty ? 420 : 540
        let width = large ? full : StatsFace.lineStart + lineWidth + 28
        let height = large ? listHeight : StatsFace.lineHeight
        let radius: CGFloat = large ? 34 : 30
        StatsFace(bloom: large ? 1 : 0, opening: large, stats: s, target: target, trouble: t, rig: player.rig, dlss: player.dlss,
                  link: link.status == .connected ? .some(link.roundTripMs) : nil,
                  listWidth: full, reduced: reduced, lineWidth: $lineWidth, listHeight: $listHeight)
            .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.36, dampingFraction: 1), value: large)
            .frame(height: height, alignment: .top)
            .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.4, dampingFraction: 0.84), value: height)
            .frame(width: width, alignment: .leading)
            .clipShape(RoundedRectangle(cornerRadius: radius, style: .continuous))
            .tvLiquidGlass(radius: radius)
            .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.44, dampingFraction: 0.82), value: width)
            .accessibilityElement(children: .combine)
            .accessibilityIdentifier("stream-stats")
            // A little past the safe area's edge, clear of the game's own corner.
            .offset(x: left ? -36 : 36, y: low ? 24 : -24)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: Alignment(horizontal: left ? .leading : .trailing, vertical: low ? .bottom : .top))
            .allowsHitTesting(false)
            // To another corner it glides.
            .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.5, dampingFraction: 0.86), value: Alignment(horizontal: left ? .leading : .trailing, vertical: low ? .bottom : .top))
    }

    /// Over the edge of the screen it stands at, by about its own height.
    static func arrival(low: Bool, large: Bool, reduced: Bool) -> AnyTransition {
        guard !reduced else { return .opacity }
        let away: CGFloat = (large ? 560 : 150) * (low ? 1 : -1)
        let move = AnyTransition.offset(y: away).combined(with: .opacity)
        return .asymmetric(insertion: move.animation(.spring(response: 0.46, dampingFraction: 0.82)),
                           removal: move.animation(.spring(response: 0.3, dampingFraction: 1)))
    }
}

/// What stands on the glass. The rate is in both forms and grows from the one into the other,
/// and the rows of the list come one after another as the glass opens, and go all at once.
private struct StatsFace: View, Animatable {
    /// 0 is the line, 1 the list.
    var bloom: Double
    let opening: Bool
    let stats: StreamStats
    let target: Int
    let trouble: StreamTrouble
    let rig: String?
    let dlss: [DlssLine]
    /// The way to the Kumori Link box and back, while there is one.
    let link: Double??
    let listWidth: CGFloat
    let reduced: Bool
    @Binding var lineWidth: CGFloat
    @Binding var listHeight: CGFloat

    var animatableData: Double {
        get { bloom }
        set { bloom = newValue }
    }

    static let lineHeight: CGFloat = 60
    /// Where the line goes on behind the rate.
    static let lineStart: CGFloat = 150
    private static let soft = Color(white: 0.82)

    var body: some View {
        let t = trouble
        ZStack(alignment: .topLeading) {
            head
            line(t)
                .fixedSize()
                .onGeometryChange(for: CGFloat.self) { $0.size.width.rounded(.up) } action: { lineWidth = $0 }
                .frame(height: Self.lineHeight)
                .padding(.leading, Self.lineStart)
                .opacity(max(0, 1 - 2.2 * bloom))
            list(t)
                .onGeometryChange(for: CGFloat.self) { $0.size.height.rounded(.up) } action: { listHeight = $0 }
                .opacity(bloom > 0.02 ? 1 : 0)
                .accessibilityHidden(bloom < 0.5)
        }
        .frame(maxWidth: .infinity, alignment: .topLeading)
    }

    private func between(_ a: CGFloat, _ b: CGFloat) -> CGFloat { a + (b - a) * bloom }

    /// How far a row of the list has come.
    private func part(_ turn: Double) -> Double {
        min(1, max(0, opening && !reduced ? 2.4 * bloom - 0.7 - 0.14 * turn : 1.8 * bloom - 0.8))
    }

    private var head: some View {
        HStack(alignment: .firstTextBaseline, spacing: between(6, 9)) {
            Text(stats.fps.map { String(format: "%.0f", $0) } ?? "--")
                .font(.system(size: between(29, 48), weight: .bold).monospacedDigit())
                .foregroundStyle(StreamInk.of(trouble.rate))
                .frame(minWidth: between(46, 0), alignment: .trailing)
            Text("fps")
                .font(.system(size: between(24, 27), weight: .medium))
                .foregroundStyle(Self.soft)
            Text("of \(target)")
                .font(.system(size: 27, weight: .medium).monospacedDigit())
                .foregroundStyle(Self.soft)
                .opacity(max(0, 1.8 * bloom - 0.8))
        }
        .lineLimit(1)
        .fixedSize()
        .frame(height: between(Self.lineHeight, 100))
        .padding(.leading, between(28, 32))
    }

    private func number(_ v: Double?, _ unit: String) -> String {
        v.map { $0.formatted(.number.precision(.fractionLength(0))) + unit } ?? "--"
    }

    private func line(_ t: StreamTrouble) -> some View {
        HStack(spacing: 26) {
            metric(number(stats.rttMs, ""), "ms", t.latency, room: 32)
            metric(StreamTrouble.loss(stats.lossPct) ?? "--", "loss", t.loss, room: 46)
        }
    }

    /// As wide as it gets, so that nothing beside it shifts as it counts.
    private func metric(_ value: String, _ unit: String, _ level: StreamTrouble.Level, room: CGFloat) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 6) {
            Text(value)
                .font(.system(size: 29, weight: .bold).monospacedDigit())
                .foregroundStyle(StreamInk.of(level))
                .frame(minWidth: room, alignment: .trailing)
            Text(unit)
                .font(.system(size: 24, weight: .medium))
                .foregroundStyle(Self.soft)
        }
        .lineLimit(1)
    }

    private func list(_ t: StreamTrouble) -> some View {
        VStack(alignment: .leading, spacing: 0) {
            // How it feels.
            fact(0, "Latency", number(stats.rttMs, " ms"), t.latency)
            fact(0, "Packet Loss", StreamTrouble.loss(stats.lossPct) ?? "--", t.loss)
            if let link { fact(1, "Kumori Link", link.map { String(format: "%.1f ms", $0) } ?? "--") }
            if t.decode > .fine { fact(1, "Decoding", number(stats.decodeMs, " ms"), t.decode) }
            Color.clear.frame(height: 16)
            // What it is.
            fact(2, "Resolution", stats.width > 0 ? "\(stats.width) \u{00D7} \(stats.height)" : "--")
            fact(2, "Bitrate", number(stats.bitrateMbps, " Mbps"))
            if let rig { fact(3, "Rig", rig) }
            if !dlss.isEmpty {
                Color.clear.frame(height: 16)
                ForEach(dlss) { fact(4, $0.name, $0.value) }
            }
            if let words = t.words {
                Text(words)
                    .font(.system(size: 24, weight: .medium))
                    .foregroundStyle(StreamInk.of(t.worst))
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, 14)
                    .opacity(part(5))
            }
        }
        .padding(.horizontal, 32)
        .padding(.top, 100)
        .padding(.bottom, 26)
        .frame(width: listWidth, alignment: .leading)
        .fixedSize()
    }

    private func fact(_ turn: Double, _ name: String, _ value: String, _ level: StreamTrouble.Level = .fine) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 18) {
            Text(name)
                .fontWeight(.medium)
                .foregroundStyle(Self.soft)
            Spacer(minLength: 0)
            Text(verbatim: value)
                .fontWeight(.semibold)
                .foregroundStyle(StreamInk.of(level))
        }
        .font(.system(size: 25).monospacedDigit())
        .lineLimit(1)
        .minimumScaleFactor(0.8)
        .frame(height: 40)
        .opacity(part(turn))
        .offset(y: reduced ? 0 : 8 * (1 - part(turn)))
    }
}
