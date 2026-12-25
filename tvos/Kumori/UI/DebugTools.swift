import SwiftUI

// Settings › Debug's three tools: the HDMI chain check, Send Log and the local API.

/// A finding's mark: its shape says ok, a warning or blocked at a glance. In the row's own
/// ink, so it stays readable on the white platter under focus.
private struct FindingMark: View {
    let level: DisplayChain.Level

    var body: some View {
        Image(systemName: symbol)
            .font(.system(size: 30, weight: .semibold))
            .foregroundStyle(level == .warning || level == .blocked ? .primary : .secondary)
            .frame(width: 44)
            .accessibilityLabel(words)
    }

    private var words: String {
        switch level {
        case .ok: return "OK"
        case .warning: return "Warning"
        case .blocked: return "Problem"
        case .unknown: return "Unknown"
        }
    }

    private var symbol: String {
        switch level {
        case .ok: return "checkmark.circle.fill"
        case .warning: return "exclamationmark.triangle.fill"
        case .blocked: return "xmark.octagon.fill"
        case .unknown: return "questionmark.circle"
        }
    }
}

/// A row that reads as one line of findings: the mark, what was checked, what was found,
/// and, under it, what to change.
private struct FindingRow: View {
    let finding: DisplayChain.Finding

    var body: some View {
        Button {} label: {
            HStack(alignment: .top, spacing: TVTokens.group) {
                FindingMark(level: finding.level)
                VStack(alignment: .leading, spacing: 6) {
                    HStack(alignment: .firstTextBaseline) {
                        Text(finding.title)
                        Spacer(minLength: TVTokens.group)
                        Text(finding.value).foregroundStyle(.rowSecondary).monospacedDigit().lineLimit(1)
                    }
                    if let detail = finding.detail {
                        Text(detail)
                            .font(TVType.caption)
                            .foregroundStyle(.rowSecondary)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                }
            }
        }
        .accessibilityElement(children: .combine)
    }
}

/// What the display chain reads as. Held here so it is read once for the page and again after
/// a test; as a plain default value it was read each time the page was redrawn.
@MainActor
private final class ChainReading: ObservableObject {
    @Published private(set) var chain = DisplayChain.read()
    func again() { chain = DisplayChain.read() }
}

/// Settings › Debug › Display Chain: whether 120 Hz and HDR get from the Apple TV through a
/// receiver to the TV or projector, what is blocking them, and a live 120 Hz test.
struct DisplayChainPage: View {
    @EnvironmentObject private var player: Player
    @StateObject private var probe = DisplayProbe()
    @StateObject private var reading = ChainReading()
    @State private var testing = false
    @State private var result: String?
    @State private var resultLevel = DisplayChain.Level.unknown
    @Environment(\.tvReduceMotion) private var reduced

    private var chain: DisplayChain { reading.chain }

    var body: some View {
        SettingsPage(symbol: "cable.connector", title: "Display Chain") {
            Section {
                ForEach(chain.findings) { f in FindingRow(finding: f) }
            }
            Section("Test") {
                Button { test() } label: {
                    SettingsRow(title: testing ? "Testing 120 Hz\u{2026}" : "Test 120 Hz Now", icon: "bolt.horizontal",
                                value: testing ? nil : "6 s")
                }
                // Not disabled while it runs: a focused row turning disabled throws focus out
                // of the page. A second press is ignored instead.
                .disabled(player.active)
                .accessibilityIdentifier("settings-test-120")
                if let result {
                    Button {} label: {
                        HStack(alignment: .top, spacing: TVTokens.group) {
                            FindingMark(level: resultLevel)
                            Text(result).fixedSize(horizontal: false, vertical: true)
                        }
                    }
                    .transition(reduced ? .opacity : .opacity.combined(with: .move(edge: .top)))
                }
                DebugRow("Refresh Now", probe.label)
            }
            if !chain.modeLines.isEmpty {
                Section("Modes Offered") {
                    ForEach(chain.modeLines, id: \.self) { line in
                        DebugRow(line, "")
                    }
                }
            }
        }
        .onAppear { probe.measure() }
        .task {
            // A test started before this page was left is still running, and reports to the
            // page that started it. This one waits for the TV to be handed back. It used to
            // wait for a report that never came, and said it was testing until left again.
            guard HDMIMode.testing else { return }
            testing = true
            while HDMIMode.testing {
                try? await Task.sleep(for: .milliseconds(250))
                if Task.isCancelled { return }
            }
            testing = false
            reading.again()
            probe.measure()
        }
        .onDisappear { probe.stop() }
        .animation(reduced ? TVMotion.reducedFade : .snappy, value: result)
    }

    private func test() {
        // A test started before leaving this page is still running; it puts the mode back
        // itself, and a second one would be refused and read as "no 120 Hz mode".
        guard !testing, !HDMIMode.testing else { return }
        testing = true
        result = nil
        HDMIMode.trial(hz: 120, seconds: 6, measure: { probe.measure() }) { mode in
            testing = false
            reading.again()
            guard let mode else {
                resultLevel = .blocked
                result = "Your TV doesn\u{2019}t offer 120 Hz"
                return
            }
            let hz = probe.measuredHz
            if let hz, hz > 100 {
                resultLevel = .ok
                result = "\(FrameHealth.hz(hz)) works at \(mode.width) \u{00D7} \(mode.height)"
            } else {
                resultLevel = .warning
                result = hz.map { "Your TV was asked for 120 Hz but stayed at \(FrameHealth.hz($0))" }
                    ?? "Your TV was asked for 120 Hz, but the rate couldn\u{2019}t be measured"
            }
            probe.measure()
        }
    }
}

/// Settings › Debug › Send Log: saves a full report and shows where to open it on a phone
/// or computer on the same network.
struct SendLogPage: View {
    @EnvironmentObject private var app: AppModel
    @EnvironmentObject private var player: Player
    @EnvironmentObject private var settings: Settings
    @EnvironmentObject private var controllers: ControllerCenter
    @ObservedObject private var api = LocalAPI.shared
    @State private var saved: LogReport.Saved?
    @State private var list: [LogReport.Saved] = []
    @State private var working = false
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        SettingsPage(symbol: "doc.text", title: "Send Log") {
            Section {
                Button { send() } label: {
                    SettingsRow(title: working ? "Saving\u{2026}" : "Send Log", icon: "square.and.arrow.up")
                }
                .accessibilityIdentifier("settings-send-log")
            }
            if let saved {
                Section("Saved") {
                    VStack(alignment: .leading, spacing: 24) {
                        HStack(alignment: .center, spacing: 40) {
                            if let url = address(saved) { ReportCode(url: url) }
                            VStack(alignment: .leading, spacing: 12) {
                                Text("Scan or open")
                                    .font(TVType.callout)
                                    .foregroundStyle(TVColor.secondary)
                                Text(address(saved) ?? "No network address")
                                    .font(TVType.callout.weight(.semibold).monospaced())
                                    .foregroundStyle(TVColor.primary)
                                    .fixedSize(horizontal: false, vertical: true)
                                Text("\(saved.name), \(ByteCountFormatter.string(fromByteCount: Int64(saved.bytes), countStyle: .file))")
                                    .font(TVType.caption)
                                    .foregroundStyle(TVColor.tertiary)
                            }
                        }
                    }
                    .padding(.vertical, 12)
                    .transition(reduced ? .opacity : .scale(scale: 0.96).combined(with: .opacity))
                }
            }
            if !list.isEmpty {
                Section("Earlier Reports") {
                    ForEach(list.prefix(10), id: \.name) { r in
                        DebugRow(r.date.formatted(date: .abbreviated, time: .shortened), ByteCountFormatter.string(fromByteCount: Int64(r.bytes), countStyle: .file))
                    }
                }
            }
        }
        .animation(reduced ? TVMotion.reducedFade : .spring(duration: 0.45, bounce: 0.2), value: saved?.name)
        .task { list = await Self.reports() }
    }

    private func address(_ s: LogReport.Saved) -> String? {
        api.baseURL.map { "\($0)/logs/\(s.name)" }
    }

    private func send() {
        guard !working else { return }
        working = true
        Task {
            saved = await LogReport.save(APIReport(app: app, player: player, settings: settings, controllers: controllers))
            list = await Self.reports()
            working = false
        }
    }

    private static func reports() async -> [LogReport.Saved] {
        await Task.detached { LogReport.saved() }.value
    }
}

/// The report's address as a QR code, drawn once per address.
private struct ReportCode: View {
    let url: String
    @State private var image: UIImage?

    var body: some View {
        ZStack {
            if let image {
                Image(uiImage: image).interpolation(.none).resizable()
            }
        }
        .frame(width: 260, height: 260)
        .padding(16)
        .background(.white, in: RoundedRectangle(cornerRadius: 24, style: .continuous))
        .accessibilityElement()
        .accessibilityLabel("QR code for the report")
        .task(id: url) { image = QRCode.image(url) }
    }
}

/// Settings › Debug › API: that the local API exists, where, and what it answers.
struct APIPage: View {
    @ObservedObject private var api = LocalAPI.shared

    var body: some View {
        SettingsPage(symbol: "network", title: "API") {
            Section {
                DebugRow("Status", api.running ? "Running" : (api.problem ?? "Starting"))
                DebugRow("Address", api.baseURL ?? "No network address")
                DebugRow("Port", "\(LocalAPI.port)")
                DebugRow("Requests Answered", api.served.formatted())
                if let last = api.lastPath { DebugRow("Last Request", last) }
            }
            Section("Endpoints") {
                ForEach(LocalAPI.endpoints, id: \.path) { e in
                    Button {} label: {
                        VStack(alignment: .leading, spacing: 4) {
                            Text(e.path).font(TVType.body.monospaced())
                            Text(e.what).font(TVType.caption).foregroundStyle(.rowSecondary)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                    }
                    .accessibilityElement(children: .combine)
                }
            }
        }
    }
}
