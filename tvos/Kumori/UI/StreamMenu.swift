import SwiftUI

/// The in-game menu. Hold Menu on a controller, or press Back on the Siri Remote. A column on the
/// left: tabs, the page of the one chosen, and what ends or changes the stream under it. The game
/// plays on beside it. Moving along the tabs turns the page, the shoulder buttons do so from
/// anywhere, and Back closes the menu.
struct StreamMenu: View {
    enum Tab: String, CaseIterable {
        case game, stream, sound, stats, controls, overlay

        var title: String { rawValue.capitalized }
        var icon: String {
            switch self {
            case .game: return "play.circle"
            case .stream: return "play.tv"
            case .sound: return "speaker.wave.2"
            case .stats: return "chart.bar"
            case .controls: return "gamecontroller"
            case .overlay: return "square.2.layers.3d"
            }
        }
        /// Where Select on the tab goes.
        func first(_ settings: Settings, _ active: StreamMode) -> String {
            switch self {
            case .game: return "menu-resume"
            case .stream: return "menu-res-\(active.resolution.rawValue)"
            case .sound: return "menu-sound"
            case .stats: return "menu-stats-\(settings.statsLabel.lowercased())"
            case .controls: return "menu-deadzone"
            case .overlay: return "overlay-on"
            }
        }
    }

    @EnvironmentObject private var player: Player
    @EnvironmentObject private var settings: Settings
    @EnvironmentObject private var app: AppModel
    @Environment(\.tvReduceMotion) private var reduced
    @Environment(\.dynamicTypeSize) private var typeSize
    @State private var tab = Tab.game
    @State private var overlayPage = StreamOverlayTab.Page.main
    @State private var confirmEnd = false
    /// Out of the way of "End this game?".
    @State private var away = false
    @State private var typing = false
    @State private var staged: StreamMode?
    @State private var stagedRate: Int?
    @State private var shown = false
    /// Where focus was last sent, so that an earlier wish stops asking.
    @State private var landing: String?
    /// How tall the page is, so the glass is no larger than what it holds.
    @State private var pageHeight: CGFloat = 300
    @FocusState private var focus: String?
    @Namespace private var lens

    private var width: CGFloat { typeSize.isAccessibilitySize ? 920 : 720 }

    var body: some View {
        let active = player.playing ?? settings.mode
        VStack(alignment: .leading, spacing: 16) {
            tabs
                .modifier(GlassReveal(shown: shown))
            page(active)
                .modifier(GlassReveal(shown: shown, delay: 0.05))
            foot(active)
                .modifier(GlassReveal(shown: shown, delay: 0.1))
        }
        .frame(width: width)
        // Never fully clear or off the screen: the focus engine would forget that End Game had the
        // focus, and nothing in the menu had it once the question was gone.
        .offset(x: away && !reduced ? -TVTokens.safeX : 0)
        .opacity(away ? 0.02 : 1)
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.38, dampingFraction: 0.92), value: away)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.42, dampingFraction: 0.88), value: tab)
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.42, dampingFraction: 0.88), value: overlayPage)
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.42, dampingFraction: 0.9), value: pageHeight)
        .animation(reduced ? TVMotion.reducedFade : .spring(response: 0.42, dampingFraction: 0.88), value: changed(active))
        .onAppear { shown = true; turned() }
        .onChange(of: tab) { _, _ in turned() }
        .onChange(of: focus) { _, now in
            // It is there. Where it goes from here is the player's.
            if now == landing { landing = nil }
            // The page turns as focus moves along the tabs.
            if let now, now.hasPrefix("tab-"), let t = Tab(rawValue: String(now.dropFirst(4))) { tab = t }
        }
        .onReceive(player.pageTurns) { by in
            guard !confirmEnd, !typing, let i = Tab.allCases.firstIndex(of: tab), Tab.allCases.indices.contains(i + by) else { return }
            tab = Tab.allCases[i + by]
            overlayPage = .main
            land("tab-\(tab.rawValue)")
        }
        .defaultFocus($focus, "menu-resume")
        // The controller hands the remote to this menu in the same moment it appears, so the
        // focus engine may not take Resume straight away. With nothing focused, Back would
        // leave the app.
        .task { await settle("menu-resume", ifNone: true) }
        .onBack {
            if tab == .overlay, overlayPage != .main {
                let from = overlayPage
                overlayPage = .main
                land(from.origin)
            } else {
                player.menuOpen = false
            }
        }
        .endSessionConfirmation(
            isPresented: $confirmEnd, title: player.game?.title ?? "this game",
            under: EndSessionUnderPicture.Stage(
                told: played,
                arrive: { away = true; player.asksEnd = true },
                // To the game it goes without the menu coming back first.
                leave: { toMenu in player.asksEnd = false; if toMenu { away = false } }
            ),
            onStay: { player.menuOpen = false },
            onCancel: { away = false; player.asksEnd = false; land("menu-end") },
            onEnd: { player.quit() }
        )
        .fullScreenCover(isPresented: $typing, onDismiss: { land("menu-type") }) {
            StreamKeyboard { typing = false }
                .presentationBackground(.clear)
        }
        // `.contain` first, so the identifier names the menu and doesn't replace the
        // identifiers of the buttons inside it.
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("stream-menu")
    }

    private var played: String {
        guard let t = player.playingFor, t >= 60 else { return "" }
        return "You’ve played for \(StreamTime.duration(t)). "
    }

    /// What lies behind the menu follows the page: the picture stands back for its filters,
    /// and the stats show while they are chosen.
    private func turned() {
        player.framed = tab == .overlay
        player.showsStats = tab == .stats
        if tab != .overlay { player.filters.bare = false; overlayPage = .main }
    }

    // MARK: Focus

    private func land(_ id: String) {
        landing = id
        Task { await settle(id) }
    }

    /// Asks for focus until it is there: what it is asked for may only just have been made.
    private func settle(_ id: String, ifNone: Bool = false) async {
        for wait in [20, 80, 160, 400, 600] {
            try? await Task.sleep(for: .milliseconds(wait))
            if Task.isCancelled || focus == id || confirmEnd || typing { return }
            if ifNone ? focus != nil || landing != nil : landing != id { return }
            focus = id
        }
    }

    // MARK: Tabs

    private var tabs: some View {
        let inside = focus?.hasPrefix("tab-") == true
        return HStack(spacing: 4) {
            ForEach(Tab.allCases, id: \.self) { t in
                Button { land(t.first(settings, player.playing ?? settings.mode)) } label: {
                    VStack(spacing: 6) {
                        Image(systemName: t.icon)
                            .symbolVariant(t == tab ? .fill : .none)
                            .font(.system(size: 30, weight: .medium))
                            .frame(height: 36)
                        Text(t.title)
                            .font(TVType.detail.weight(.semibold))
                            .minimumScaleFactor(0.6)
                    }
                }
                .buttonStyle(TabStyle(chosen: t == tab, lens: lens))
                // Up from the page always comes to the tab it belongs to. Its neighbours
                // open up from there.
                .disabled(!inside && t != tab)
                .focused($focus, equals: "tab-\(t.rawValue)")
                .accessibilityAddTraits(t == tab ? .isSelected : [])
                .accessibilityIdentifier("tab-\(t.rawValue)")
            }
        }
        .padding(8)
        .frame(width: width)
        .tvLiquidGlass(radius: 36)
        .focusSection()
    }

    private struct TabStyle: ButtonStyle {
        let chosen: Bool
        let lens: Namespace.ID

        func makeBody(configuration: Configuration) -> some View { Face(label: configuration.label, chosen: chosen, lens: lens) }

        private struct Face<Label: View>: View {
            let label: Label
            let chosen: Bool
            let lens: Namespace.ID
            @Environment(\.isFocused) private var focused
            @Environment(\.tvReduceMotion) private var reduced

            var body: some View {
                label
                    .foregroundStyle(focused ? TVColor.ink : chosen ? TVColor.primary : Color(white: 0.82))
                    .lineLimit(1)
                    .frame(maxWidth: .infinity, minHeight: 88)
                    .background {
                        if chosen {
                            // One lens that glides from tab to tab.
                            StreamPlatter(on: focused, chosen: true, radius: 28)
                                .matchedGeometryEffect(id: "lens", in: lens)
                        }
                    }
                    .contentShape(RoundedRectangle(cornerRadius: 28, style: .continuous))
                    .scaleEffect(focused && !reduced ? 1.04 : 1)
                    .animation(reduced ? TVMotion.reducedFade : TVMotion.lift, value: focused)
            }
        }
    }

    // MARK: The page

    private func page(_ active: StreamMode) -> some View {
        // What the screen has left under the tabs, and over the buttons where there are some.
        let most: CGFloat = tab == .game || tab == .stream ? 690 : 836
        let longer = pageHeight > most
        return ScrollView(.vertical) {
            VStack(alignment: .leading, spacing: 4) {
                switch tab {
                case .game: game
                case .stream: stream(active)
                case .sound: sound
                case .stats: stats
                case .controls: controls
                case .overlay: StreamOverlayTab(filters: player.filters, page: $overlayPage, focus: $focus, land: land)
                }
            }
            .tvPlatterList(lift: 1.025)
            // Room for the row with focus to come closer without being cut off.
            .padding(20)
            // And for the last row to stand clear of the soft edge.
            .padding(.bottom, longer ? 36 : 0)
            .frame(maxWidth: .infinity, alignment: .leading)
            .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { pageHeight = $0 }
        }
        .scrollIndicators(.hidden)
        .scrollDisabled(!longer)
        .frame(width: width, height: min(pageHeight, most))
        // More below: the page fades out instead of ending in the middle of a row.
        .mask {
            VStack(spacing: 0) {
                Color.black
                LinearGradient(colors: [.black, longer ? .clear : .black], startPoint: .top, endPoint: .bottom).frame(height: 56)
            }
        }
        .clipShape(RoundedRectangle(cornerRadius: 40, style: .continuous))
        .tvLiquidGlass(radius: 40)
        .focusSection()
    }

    private func title(_ text: String) -> some View {
        Text(text)
            .font(TVType.section)
            .foregroundStyle(TVColor.primary)
            .lineLimit(2)
            .minimumScaleFactor(0.7)
            .padding(.horizontal, 24)
            .padding(.top, 10)
            .accessibilityAddTraits(.isHeader)
    }

    // MARK: Game

    @ViewBuilder private var game: some View {
        title(player.game?.title ?? "Game")
        StreamTime()
            .padding(.horizontal, 24)
            .padding(.top, 10)
            .padding(.bottom, 18)
        Button { player.menuOpen = false } label: { StreamRowLabel(title: "Resume", icon: "play.fill") }
            .buttonStyle(StreamRowStyle(chosen: true))
            .focused($focus, equals: "menu-resume")
            .accessibilityIdentifier("menu-resume")
        Button { typing = true } label: { StreamRowLabel(title: "Type in the Game", icon: "keyboard") }
            .buttonStyle(StreamRowStyle())
            .focused($focus, equals: "menu-type")
            .accessibilityIdentifier("menu-type")
        Button { player.refreshPicture() } label: { StreamRowLabel(title: "Refresh Picture", icon: "arrow.clockwise") }
            .buttonStyle(StreamRowStyle())
            .focused($focus, equals: "menu-refresh")
            .accessibilityIdentifier("menu-refresh")
        Button { player.renew() } label: { StreamRowLabel(title: "Reconnect", icon: "arrow.triangle.2.circlepath") }
            .buttonStyle(StreamRowStyle())
            .focused($focus, equals: "menu-reconnect")
            .accessibilityIdentifier("menu-reconnect")
    }

    // MARK: Stream

    @ViewBuilder private func stream(_ active: StreamMode) -> some View {
        let chosen = staged ?? active
        StreamHeading(text: "Resolution")
        HStack(spacing: 6) {
            ForEach(Resolution.allCases, id: \.self) { r in
                let mode = Self.mode(r, preferring: chosen.fps, membership: app.membership)
                Button { stage(mode, active: active) } label: { Text(r.label).monospacedDigit() }
                    .buttonStyle(StreamRowStyle(alignment: .center, chosen: r == chosen.resolution))
                    .disabled(mode == nil)
                    .focused($focus, equals: "menu-res-\(r.rawValue)")
                    .accessibilityAddTraits(r == chosen.resolution ? .isSelected : [])
                    .accessibilityIdentifier("menu-res-\(r.rawValue)")
            }
        }
        .focusSection()
        StreamHeading(text: "Frame Rate")
        HStack(spacing: 6) {
            ForEach(StreamMode.rates, id: \.self) { fps in
                let mode = StreamMode(resolution: chosen.resolution, fps: fps)
                Button { stage(mode, active: active) } label: { Text("\(fps) fps").monospacedDigit() }
                    .buttonStyle(StreamRowStyle(alignment: .center, chosen: fps == chosen.fps))
                    .disabled(Capabilities.check(mode, membership: app.membership).blocked)
                    .focused($focus, equals: "menu-fps-\(fps)")
                    .accessibilityAddTraits(fps == chosen.fps ? .isSelected : [])
                    .accessibilityIdentifier("menu-fps-\(fps)")
            }
        }
        .focusSection()
        let rates = Settings.bitrates, rate = stagedRate ?? player.bitrate
        let at = rates.lastIndex { $0 <= rate } ?? 0
        StreamSlider(title: "Bitrate", value: Settings.bitrateLabel(rate), share: Double(at) / Double(rates.count - 1),
                     id: "menu-bitrate", focus: $focus) { by in
            let next = rates[min(max(at + by, 0), rates.count - 1)]
            stagedRate = next == player.bitrate ? nil : next
        }
        .padding(.top, 14)
        StreamHeading(text: "From the next launch")
        toggle("HUD Sharpness", settings.finerHud, "menu-hud") { settings.finerHud.toggle() }
        toggle("NVIDIA Reflex", settings.reflex, "menu-reflex") { settings.reflex.toggle() }
        toggle("Save Game Settings", settings.saveGameSettings, "menu-save") { settings.saveGameSettings.toggle() }
    }

    /// Something in the Stream tab waits to be applied.
    private func changed(_ active: StreamMode) -> Bool { (staged != nil && staged != active) || stagedRate != nil }

    /// Choosing the mode already playing un-stages any change.
    private func stage(_ mode: StreamMode?, active: StreamMode) {
        guard let mode else { return }
        staged = mode == active ? nil : mode
    }

    /// `r` at the rate already chosen if this Apple TV and the membership allow it, otherwise
    /// at 60. Nil if `r` can't be played at all.
    private static func mode(_ r: Resolution, preferring fps: Int, membership: Membership?) -> StreamMode? {
        for rate in [fps, 60] {
            let m = StreamMode(resolution: r, fps: rate)
            if !Capabilities.check(m, membership: membership).blocked { return m }
        }
        return nil
    }

    private func toggle(_ name: String, _ on: Bool, _ id: String, _ flip: @escaping () -> Void) -> some View {
        Button(action: flip) { StreamRowLabel(title: name, value: on ? "On" : "Off") }
            .buttonStyle(StreamRowStyle())
            .focused($focus, equals: id)
            .accessibilityValue(on ? "On" : "Off")
            .accessibilityIdentifier(id)
    }

    // MARK: Sound

    @ViewBuilder private var sound: some View {
        toggle("Game Sound", !player.muted, "menu-sound") { player.muted.toggle() }
        StreamHeading(text: "From the next launch")
        choice(AudioLayout.allCases.map { ("menu-audio-\($0.rawValue)", $0.label, $0 == settings.audioLayout) }) { i in
            settings.audioLayout = AudioLayout.allCases[i]
        }
    }

    /// One of a few, a row each, with a check at the one in use.
    private func choice(_ options: [(id: String, title: String, chosen: Bool)], pick: @escaping (Int) -> Void) -> some View {
        ForEach(Array(options.enumerated()), id: \.element.id) { i, o in
            Button { pick(i) } label: { StreamRowLabel(title: o.title, mark: o.chosen ? "checkmark" : nil) }
                .buttonStyle(StreamRowStyle())
                .focused($focus, equals: o.id)
                .accessibilityAddTraits(o.chosen ? .isSelected : [])
                .accessibilityIdentifier(o.id)
        }
    }

    // MARK: Stats

    @ViewBuilder private var stats: some View {
        choice(["Off", "Compact", "Detailed"].map { ("menu-stats-\($0.lowercased())", $0, $0 == settings.statsLabel) }) { i in
            if i > 0 { settings.statsDetailed = i == 2 }
            settings.showStats = i > 0
        }
        StreamHeading(text: "Position")
        choice(StatsCorner.allCases.map { ("menu-corner-\($0.rawValue)", $0.label, $0 == settings.statsCorner) }) { i in
            settings.statsCorner = StatsCorner.allCases[i]
        }
    }

    // MARK: Controls

    @ViewBuilder private var controls: some View {
        let zones = Settings.deadZones, zone = zones.firstIndex(of: settings.deadZone) ?? 0
        StreamSlider(title: "Stick Dead Zone", value: "\(settings.deadZone)%", share: Double(zone) / Double(zones.count - 1),
                     id: "menu-deadzone", focus: $focus) { by in
            settings.deadZone = zones[min(max(zone + by, 0), zones.count - 1)]
            player.applyFeel()
        }
        let speeds = Settings.mouseSensitivities, speed = speeds.firstIndex(of: settings.mouseSensitivity) ?? 3
        StreamSlider(title: "Mouse Mode Speed", value: settings.mouseSensitivityLabel, share: Double(speed) / Double(speeds.count - 1),
                     id: "menu-mouse", focus: $focus) { by in
            settings.mouseSensitivity = speeds[min(max(speed + by, 0), speeds.count - 1)]
            player.applyFeel()
        }
        StreamHeading(text: "Vibration")
        HStack(spacing: 6) {
            ForEach(Settings.vibrations, id: \.0) { v, name in
                Button {
                    settings.vibration = v
                    player.applyFeel()
                    // Felt at once in the hand that chose it.
                    if v > 0 { player.sampleRumble() }
                } label: { Text(name) }
                    .buttonStyle(StreamRowStyle(alignment: .center, chosen: settings.vibration == v))
                    .focused($focus, equals: "menu-vibration-\(v)")
                    .accessibilityAddTraits(settings.vibration == v ? .isSelected : [])
                    .accessibilityIdentifier("menu-vibration-\(v)")
            }
        }
        .focusSection()
    }

    // MARK: Under the page

    @ViewBuilder private func foot(_ active: StreamMode) -> some View {
        if tab == .game {
            pane {
                Button { player.leave() } label: { Text("Leave Game Running") }
                    .buttonStyle(StreamRowStyle(alignment: .center))
                    .focused($focus, equals: "menu-leave")
                    .accessibilityIdentifier("menu-leave")
                Button { withoutAnimation { confirmEnd = true } } label: { Text("End Game") }
                    .buttonStyle(StreamRowStyle(alignment: .center, ending: true))
                    .focused($focus, equals: "menu-end")
                    .accessibilityIdentifier("menu-end")
            }
        } else if tab == .stream, changed(active) {
            pane {
                // What is staged stays as it is: clearing it here swapped the pressed button
                // for something else while the menu was still fading out.
                Button { player.change(to: staged ?? active, bitrate: stagedRate ?? player.bitrate) } label: {
                    Text(staged.map { "Switch to \($0.label)" } ?? (stagedRate == 0 ? "Reconnect" : "Reconnect at \(Settings.bitrateLabel(stagedRate ?? 0))"))
                }
                .buttonStyle(StreamRowStyle(alignment: .center, chosen: true))
                .focused($focus, equals: "menu-apply-mode")
                .accessibilityIdentifier("menu-apply-mode")
            }
        }
    }

    private func pane<Content: View>(@ViewBuilder _ content: () -> Content) -> some View {
        HStack(spacing: 6) { content() }
            .padding(12)
            .frame(width: width)
            .tvLiquidGlass(radius: 32)
            .focusSection()
            .transition(.opacity)
    }
}

/// How long the game has been played and how much of the session is left, with the month's play
/// time under it. Counts by itself.
private struct StreamTime: View {
    @EnvironmentObject private var player: Player
    @EnvironmentObject private var settings: Settings

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { _ in
            let span = player.sessionSpan
            VStack(alignment: .leading, spacing: 14) {
                line(player.playingFor.map { "Playing for \(Self.duration($0))" } ?? "", span.map { "\($0.label) left" },
                     span?.low == true ? StreamInk.felt : TVColor.primary)
                if let span {
                    StreamBar(share: 1 - span.used, ink: span.low ? StreamInk.felt : TVColor.primary, height: 8)
                }
                if let left = player.timeLeft, !left.unlimited {
                    line("This month", "\(left.label) left", left.seconds < 3600 ? StreamInk.felt : TVColor.primary)
                }
                if settings.idleMinutes > 0, let idle = player.idleSecondsLeft {
                    line("Ends without input", "in \(max(1, Int(idle.rounded(.up)) / 60)) min", player.idleLeft != nil ? StreamInk.felt : TVColor.primary)
                }
            }
        }
        .accessibilityElement(children: .combine)
        .accessibilityIdentifier("menu-time")
    }

    private func line(_ name: String, _ value: String?, _ ink: Color) -> some View {
        HStack {
            Text(name).foregroundStyle(.streamSoft)
            Spacer(minLength: 16)
            if let value { Text(value).foregroundStyle(ink).contentTransition(.numericText(countsDown: true)) }
        }
        .font(TVType.caption.weight(.medium).monospacedDigit())
        .lineLimit(1)
        .minimumScaleFactor(0.7)
    }

    static func duration(_ t: TimeInterval) -> String {
        let m = Int(t) / 60
        if m < 60 { return "\(max(m, 1)) min" }
        return m % 60 == 0 ? "\(m / 60) h" : "\(m / 60) h \(m % 60) min"
    }
}
