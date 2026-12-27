import SwiftUI

/// The stream's measurements, in the corner chosen in Settings: one line, or a calm list with
/// each name on the left and its value on the right. The same as the PC app's, in sizes for a
/// sofa. A value turns amber, then red, only when it is bad enough to feel, and then one sentence
/// says what that means. A number that hasn't arrived is two dashes, never a zero.
struct StreamStatsPanel: View {
    @EnvironmentObject private var player: Player
    @EnvironmentObject private var settings: Settings
    @Environment(\.tvReduceMotion) private var reduced

    private var s: StreamStats { player.stats }
    private var target: Int { s.targetFps ?? player.playing?.fps ?? settings.mode.fps }

    private var trouble: StreamTrouble {
        StreamTrouble(rttMs: s.rttMs, lossPct: s.lossPct, decodeMs: s.decodeMs, shortfall: player.belowTarget.map {
            FrameHealth.words($0, target: target, shown: s.shownFps, decoded: s.decodedFps, refresh: s.refreshHz)
        })
    }

    var body: some View {
        let t = trouble, large = settings.statsDetailed
        // The menu covers the left side.
        let left = settings.statsCorner.left && !player.menuOpen, low = settings.statsCorner.low
        ZStack(alignment: .topLeading) {
            if large { list(t).transition(.opacity) } else { line(t).transition(.opacity) }
        }
        .clipShape(RoundedRectangle(cornerRadius: large ? 34 : 30, style: .continuous))
        .tvLiquidGlass(radius: large ? 34 : 30)
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier("stream-stats")
        // A little past the safe area's edge, clear of the game's own corner.
        .offset(x: left ? -36 : 36, y: low ? 24 : -24)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: Alignment(horizontal: left ? .leading : .trailing, vertical: low ? .bottom : .top))
        .allowsHitTesting(false)
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.5, dampingFraction: 0.86), value: settings.statsDetailed)
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.55, dampingFraction: 0.88), value: settings.statsCorner)
        .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.3), value: t.words)
    }

    private static let soft = Color(white: 0.82)

    private var rate: String { s.fps.map { String(format: "%.0f", $0) } ?? "--" }

    private func number(_ v: Double?, _ digits: Int, _ unit: String) -> String {
        v.map { $0.formatted(.number.precision(.fractionLength(digits))) + unit } ?? "--"
    }

    // MARK: One line

    private func line(_ t: StreamTrouble) -> some View {
        HStack(spacing: 26) {
            metric(rate, "fps", t.rate, room: 46)
            metric(number(s.rttMs, 0, ""), "ms", t.latency, room: 32)
            metric(StreamTrouble.loss(s.lossPct) ?? "--", "loss", t.loss, room: 46)
        }
        .padding(.horizontal, 28)
        .frame(height: 60)
        .fixedSize()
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

    // MARK: The list

    private func list(_ t: StreamTrouble) -> some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .firstTextBaseline, spacing: 9) {
                Text(rate)
                    .font(.system(size: 48, weight: .bold).monospacedDigit())
                    .foregroundStyle(StreamInk.of(t.rate))
                Text("fps of \(target)")
                    .font(.system(size: 27, weight: .medium).monospacedDigit())
                    .foregroundStyle(Self.soft)
            }
            .padding(.bottom, 14)
            fact("Latency", number(s.rttMs, 0, " ms"), t.latency)
            fact("Jitter", number(s.jitterMs, 1, " ms"))
            fact("Packet Loss", StreamTrouble.loss(s.lossPct) ?? "--", t.loss)
            fact("Bitrate", number(s.bitrateMbps, 1, " Mbps"))
            Color.clear.frame(height: 18)
            fact("Resolution", s.width > 0 ? "\(s.width) \u{00D7} \(s.height)" : "--")
            fact("Codec", s.codec.map(CodecChoice.name) ?? "--")
            fact("Decoding", number(s.decodeMs, 1, " ms"), t.decode)
            fact("Frames Dropped", (s.framesDropped ?? s.framesDroppedHere).map { $0.formatted() } ?? "--")
            fact("TV", s.refreshHz.map { FrameHealth.hz($0) } ?? "--")
            if let rig = player.rig {
                Color.clear.frame(height: 18)
                fact("Rig", rig)
            }
            if let words = t.words {
                Text(words)
                    .font(.system(size: 24, weight: .medium))
                    .foregroundStyle(StreamInk.of(t.worst))
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, 18)
                    .transition(.opacity)
            }
        }
        .padding(.horizontal, 32)
        .padding(.top, 20)
        .padding(.bottom, 28)
        .frame(width: 440, alignment: .leading)
    }

    private func fact(_ name: String, _ value: String, _ level: StreamTrouble.Level = .fine) -> some View {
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
    }
}
