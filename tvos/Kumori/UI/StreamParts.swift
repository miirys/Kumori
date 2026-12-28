import SwiftUI

// What the screens over the stream are made of. One pane of glass holds quiet rows; the row with
// focus is a white platter that comes a little closer. Nothing here is glass itself: glass on
// glass clouds both into flat grey.

enum StreamInk {
    /// Bad enough to feel: #FFC74D.
    static let felt = Color(red: 1, green: 0xC7 / 255, blue: 0x4D / 255)
    /// Bad enough to spoil the game: #FF8F87.
    static let bad = Color(red: 1, green: 0x8F / 255, blue: 0x87 / 255)

    static func of(_ level: StreamTrouble.Level) -> Color {
        level == .bad ? bad : level == .felt ? felt : TVColor.primary
    }
}

/// Values and small headings: light enough on glass over a bright game, dark on the platter.
struct StreamSoft: ShapeStyle {
    func resolve(in environment: EnvironmentValues) -> Color {
        environment.tvOnPlatter ? TVColor.inkSecondary : Color(white: 0.82)
    }
}

extension ShapeStyle where Self == StreamSoft {
    static var streamSoft: StreamSoft { StreamSoft() }
}

/// The platter behind whatever has focus.
struct StreamPlatter: View {
    let on: Bool
    var chosen = false
    var radius: CGFloat = 20

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: radius, style: .continuous)
        ZStack {
            shape.fill(Color.white.opacity(chosen ? 0.17 : 0))
            shape.fill(TVColor.platter)
                .opacity(on ? 1 : 0)
                .shadow(color: .black.opacity(on ? 0.4 : 0), radius: on ? 18 : 0, y: on ? 8 : 0)
        }
    }
}

/// A row on the menu's glass.
struct StreamRowStyle: ButtonStyle {
    var height: CGFloat = 72
    var alignment: Alignment = .leading
    var chosen = false
    /// Ends or deletes something: plain until it has focus, and red words then.
    var ending = false

    func makeBody(configuration: Configuration) -> some View { Row(configuration: configuration, style: self) }

    private struct Row: View {
        let configuration: ButtonStyleConfiguration
        let style: StreamRowStyle
        @Environment(\.tvPlatterGlides) private var glides
        @Environment(\.isFocused) private var focused
        @Environment(\.isEnabled) private var enabled
        @Environment(\.tvReduceMotion) private var reduced

        var body: some View {
            let lifted = focused && !reduced
            configuration.label
                .font(TVType.body.weight(focused || style.chosen ? .semibold : .medium))
                .foregroundStyle(focused ? (style.ending ? TVColor.dangerInk : TVColor.ink) : TVColor.primary)
                .environment(\.tvOnPlatter, focused)
                .lineLimit(1)
                .minimumScaleFactor(0.7)
                .padding(.horizontal, style.alignment == .center ? 14 : 24)
                .frame(maxWidth: .infinity, minHeight: style.height, alignment: style.alignment)
                .background { StreamPlatter(on: focused && !glides, chosen: style.chosen) }
                .contentShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
                .scaleEffect(lifted ? (configuration.isPressed ? 1 : 1.025) : 1)
                .tvPlatterRow(focused, radius: 20, pressed: configuration.isPressed)
                .zIndex(focused ? 1 : 0)
                .opacity(enabled ? 1 : 0.38)
                .animation(reduced ? TVMotion.reducedFade : TVMotion.lift, value: focused)
                .animation(reduced ? nil : .spring(duration: 0.2, bounce: 0), value: configuration.isPressed)
        }
    }
}

/// A row's name on the left and what it is set to on the right.
struct StreamRowLabel: View {
    let title: String
    var icon: String?
    var value: String?
    /// The symbol at the far end: a check, or a chevron where more opens.
    var mark: String?

    var body: some View {
        HStack(spacing: 20) {
            if let icon {
                Image(systemName: icon)
                    .font(TVType.callout.weight(.semibold))
                    .frame(width: 36)
                    .accessibilityHidden(true)
            }
            Text(title)
            Spacer(minLength: 16)
            if let value {
                Text(value).foregroundStyle(.streamSoft)
                    .contentTransition(.numericText())
            }
            if let mark {
                Image(systemName: mark)
                    .font(TVType.caption.weight(.bold))
                    .foregroundStyle(.streamSoft)
                    .accessibilityHidden(true)
            }
        }
    }
}

/// The small heading over a few rows.
struct StreamHeading: View {
    let text: String

    var body: some View {
        Text(text)
            .font(TVType.caption.weight(.semibold))
            .foregroundStyle(.streamSoft)
            .padding(.horizontal, 24)
            .padding(.top, 18)
            .padding(.bottom, 4)
            .accessibilityAddTraits(.isHeader)
    }
}

/// A slider for a controller: with focus on it, left and right move it, up and down go on.
struct StreamSlider: View {
    let title: String
    let value: String
    /// How far along it is, from 0 to 1, and where on it nothing is changed.
    let share: Double
    var rest = 0.0
    /// It picks a colour: the track shows them.
    var hue = false
    let id: String
    let focus: FocusState<String?>.Binding
    /// One press to the left (-1) or to the right (1).
    let step: (Int) -> Void
    @Environment(\.tvReduceMotion) private var reduced
    @Environment(\.tvPlatterGlides) private var glides

    private var focused: Bool { focus.wrappedValue == id }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack {
                Text(title)
                Spacer(minLength: 16)
                Text(value).monospacedDigit().foregroundStyle(.streamSoft)
            }
            .font(TVType.callout.weight(focused ? .semibold : .medium))
            .lineLimit(1)
            .minimumScaleFactor(0.7)
            track
        }
        .environment(\.tvOnPlatter, focused)
        .foregroundStyle(focused ? TVColor.ink : TVColor.primary)
        .padding(.horizontal, 24)
        .padding(.vertical, 18)
        .background { StreamPlatter(on: focused && !glides) }
        .contentShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
        .scaleEffect(focused && !reduced ? 1.025 : 1)
        .tvPlatterRow(focused, radius: 20)
        .zIndex(focused ? 1 : 0)
        .animation(reduced ? TVMotion.reducedFade : TVMotion.lift, value: focused)
        .focusable()
        .focused(focus, equals: id)
        .onMoveCommand { direction in
            switch direction {
            case .left: step(-1)
            case .right: step(1)
            case .up: goOn(.up)
            case .down: goOn(.down)
            @unknown default: break
            }
        }
        .onChange(of: focused) { _, now in now ? listen() : LinkNavigator.shared.stopListening(id) }
        // `step` counts from the value it was made with.
        .onChange(of: share) { _, _ in if focused { listen() } }
        .onAppear { if focused { listen() } }
        .onDisappear { LinkNavigator.shared.stopListening(id) }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(title)
        .accessibilityValue(value)
        .accessibilityAdjustableAction { step($0 == .increment ? 1 : -1) }
        .accessibilityIdentifier(id)
    }

    /// Kumori Link's controllers move focus themselves, so they ask here first.
    private func listen() {
        LinkNavigator.shared.listen(id) { direction in
            switch direction {
            case .left: step(-1)
            case .right: step(1)
            default: return false
            }
            return true
        }
    }

    /// Up and down leave the slider. Where the system keeps the press for the slider, focus is
    /// moved for it.
    private func goOn(_ direction: LinkNavigator.Direction) {
        Task { @MainActor in
            try? await Task.sleep(for: .milliseconds(60))
            if focused { LinkNavigator.shared.nudge(direction) }
        }
    }

    private var track: some View {
        GeometryReader { g in
            let w = g.size.width, x = w * min(max(share, 0), 1), from = w * min(max(rest, 0), 1)
            let ink = focused ? TVColor.ink : TVColor.primary
            ZStack(alignment: .leading) {
                if hue {
                    Capsule().fill(LinearGradient(colors: (0...12).map { Color(hue: Double($0) / 12, saturation: 0.75, brightness: 0.95) },
                                                  startPoint: .leading, endPoint: .trailing))
                        .frame(height: 10)
                } else {
                    Capsule().fill(ink.opacity(0.24)).frame(height: 10)
                    Capsule().fill(ink)
                        .frame(width: abs(x - from), height: 10)
                        .offset(x: min(x, from))
                }
                Circle()
                    .fill(focused ? TVColor.ink : TVColor.primary)
                    .frame(width: 26, height: 26)
                    .offset(x: min(max(x - 13, 0), w - 26))
            }
            .frame(height: g.size.height)
            .animation(reduced ? nil : .spring(response: 0.26, dampingFraction: 0.9), value: share)
        }
        .frame(height: 26)
    }
}

/// A plain bar that fills from the left.
struct StreamBar: View {
    let share: Double
    var ink = TVColor.primary
    var height: CGFloat = 10

    var body: some View {
        GeometryReader { g in
            ZStack(alignment: .leading) {
                Capsule().fill(Color.white.opacity(0.18))
                Capsule().fill(ink).frame(width: max(height, g.size.width * min(max(share, 0), 1)))
            }
        }
        .frame(height: height)
        .accessibilityHidden(true)
    }
}

/// The turning ring beside a message while something is on its way. It turns evenly, once in
/// little over a second. Core Animation moves it, so it goes on smoothly while the main thread
/// works. With Reduce Motion it breathes instead.
struct StreamRing: UIViewRepresentable {
    var size: CGFloat = 30
    @Environment(\.tvReduceMotion) private var reduced

    func makeUIView(context: Context) -> Turning { Turning(size: size) }
    func updateUIView(_ v: Turning, context: Context) { v.reduced = reduced }
    func sizeThatFits(_ proposal: ProposedViewSize, uiView: Turning, context: Context) -> CGSize? { CGSize(width: size, height: size) }

    final class Turning: UIView {
        private let track = CAShapeLayer(), arc = CAShapeLayer()
        var reduced = false { didSet { if reduced != oldValue { turn() } } }

        init(size: CGFloat) {
            super.init(frame: CGRect(x: 0, y: 0, width: size, height: size))
            isUserInteractionEnabled = false
            isAccessibilityElement = false
            let line = size * 0.12
            let circle = UIBezierPath(ovalIn: bounds.insetBy(dx: line / 2, dy: line / 2)).cgPath
            for (l, alpha) in [(track, 0.2), (arc, 1.0)] {
                l.frame = bounds
                l.path = circle
                l.fillColor = nil
                l.strokeColor = UIColor(white: 1, alpha: alpha).cgColor
                l.lineWidth = line
                l.lineCap = .round
                layer.addSublayer(l)
            }
            arc.strokeEnd = 0.28
        }

        @available(*, unavailable)
        required init?(coder: NSCoder) { fatalError("not used") }

        override func didMoveToWindow() {
            super.didMoveToWindow()
            turn()
            // The system takes the animation off with the app in the background.
            NotificationCenter.default.removeObserver(self)
            if window != nil {
                NotificationCenter.default.addObserver(self, selector: #selector(turn), name: UIApplication.willEnterForegroundNotification, object: nil)
            }
        }

        @objc private func turn() {
            arc.removeAllAnimations()
            guard window != nil else { return }
            let a: CABasicAnimation
            if reduced {
                a = CABasicAnimation(keyPath: "opacity")
                a.fromValue = 1
                a.toValue = 0.4
                a.duration = 1.2
                a.autoreverses = true
            } else {
                a = CABasicAnimation(keyPath: "transform.rotation.z")
                a.fromValue = 0
                a.toValue = 2 * Double.pi
                a.duration = 1.1
            }
            a.repeatCount = .infinity
            arc.add(a, forKey: "turn")
        }
    }
}
