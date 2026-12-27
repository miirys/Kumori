import SwiftUI

// Panels and action buttons for the in-game menu, dialogs and Settings: one neutral graphite
// glass, one focus treatment, one destructive colour. Nothing here takes its colour from the
// game's art, so a panel reads the same over a sunset, a night sky or a white menu screen.

extension TVColor {
    /// The glass's own colour: a near-black graphite, laid over a blur of whatever is behind.
    static let glassFill = Color(white: 0.075)
    /// Text on a focused platter. 17:1 on the platter.
    static let ink = Color(white: 0.07)
    /// Values and details on a focused platter. 5:1 at its darkest. The system's own second
    /// level of ink is 3.7:1.
    static let inkSecondary = Color(white: 0.36)
    /// Symbols on a focused platter that only decorate, such as a row's chevron.
    static let inkTertiary = Color(white: 0.55)
    /// Ending something, on dark: #FF6B61, 6.9:1 on the glass.
    static let danger = Color(red: 1, green: 0x6B / 255, blue: 0x61 / 255)
    /// Ending something, on the light platter: #C4161C, 5.9:1 on the platter.
    static let dangerInk = Color(red: 0xC4 / 255, green: 0x16 / 255, blue: 0x1C / 255)

    /// Nearly used up, such as the month's play time: #FFC74D.
    static let low = Color(red: 1, green: 0xC7 / 255, blue: 0x4D / 255)

    /// The focused platter: white, a touch brighter at the top, as the system's are lit.
    static let platter = LinearGradient(colors: [Color(white: 0.98), Color(white: 0.89)],
                                        startPoint: .top, endPoint: .bottom)
}

private struct TVOnPlatterKey: EnvironmentKey {
    static let defaultValue = false
}

extension EnvironmentValues {
    /// The row around this has focus, so it is dark text on a light platter.
    var tvOnPlatter: Bool {
        get { self[TVOnPlatterKey.self] }
        set { self[TVOnPlatterKey.self] = newValue }
    }
}

/// A row's value or detail, readable on the glass and on the platter. `.secondary` on a `Text`
/// is always half of the text colour, 3.7:1 on the platter, whatever levels the row sets.
struct TVRowSecondary: ShapeStyle {
    func resolve(in environment: EnvironmentValues) -> Color {
        environment.tvOnPlatter ? TVColor.inkSecondary : TVColor.tertiary
    }
}

extension ShapeStyle where Self == TVRowSecondary {
    static var rowSecondary: TVRowSecondary { TVRowSecondary() }
}

private struct TVGlass<S: InsettableShape>: ViewModifier {
    let shape: S
    /// How much of the graphite tint lies over the blur. Lower lets more of what's behind
    /// (Settings' drifting light) through.
    var tint: Double = 0.74
    @Environment(\.tvReduceTransparency) private var opaque

    func body(content: Content) -> some View {
        content
            .background {
                if opaque {
                    shape.fill(TVColor.panel)
                } else {
                    ZStack {
                        shape.fill(.ultraThinMaterial)
                        shape.fill(TVColor.glassFill.opacity(tint))
                        // Light catching the top of the glass: a soft sheen that fades out
                        // a third of the way down, never a drawn edge.
                        shape.fill(
                            LinearGradient(stops: [
                                .init(color: .white.opacity(0.07), location: 0),
                                .init(color: .white.opacity(0), location: 0.34),
                            ], startPoint: .top, endPoint: .bottom)
                        )
                    }
                }
            }
    }
}

extension View {
    /// Neutral graphite glass behind content: the in-game menu, dialogs, the Settings pane.
    func tvGlass(radius: CGFloat = TVTokens.panelRadius, tint: Double = 0.74) -> some View {
        modifier(TVGlass(shape: RoundedRectangle(cornerRadius: radius, style: .continuous), tint: tint))
    }
}

/// A button that sits on glass or on the page with a quiet fill, and lifts onto a white
/// platter under focus, the text turning dark with it. The same spring as Settings rows, so
/// focus feels the same everywhere.
///
/// - `role: .destructive` draws the label red, on the glass and on the platter.
/// - `selected` marks the current choice in a group (a resolution chip) while focus is
///   elsewhere.
struct TVActionStyle: ButtonStyle {
    enum Shape { case capsule, rounded }

    var role: ButtonRole?
    var shape: Shape = .rounded
    var selected = false
    var height: CGFloat = 76
    /// Text alignment inside the button.
    var alignment: Alignment = .leading

    func makeBody(configuration: Configuration) -> some View {
        TVActionBody(configuration: configuration, style: self)
    }
}

private struct TVActionBody: View {
    let configuration: ButtonStyleConfiguration
    let style: TVActionStyle
    @Environment(\.isFocused) private var focused
    @Environment(\.isEnabled) private var enabled
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        let lifted = focused && !reduced
        let destructive = style.role == .destructive
        configuration.label
            .font(TVType.body.weight(focused || style.selected ? .semibold : .medium))
            .labelStyle(TVActionLabelStyle())
            .foregroundStyle(ink(destructive: destructive))
            .lineLimit(1)
            // Large text shrinks a little before it is cut off with dots.
            .minimumScaleFactor(0.75)
            .padding(.horizontal, style.shape == .capsule ? 36 : 28)
            .frame(maxWidth: .infinity, minHeight: style.height, alignment: style.alignment)
            .background { background(lifted: lifted) }
            .contentShape(outline)
            .scaleEffect(lifted ? (configuration.isPressed ? 1.0 : 1.04) : 1)
            .zIndex(focused ? 1 : 0)
            .opacity(enabled ? 1 : 0.38)
            .animation(reduced ? TVMotion.reducedFade : TVMotion.lift, value: focused)
            .animation(reduced ? nil : .spring(duration: 0.2, bounce: 0), value: configuration.isPressed)
    }

    private var outline: AnyShape {
        style.shape == .capsule
            ? AnyShape(Capsule(style: .continuous))
            : AnyShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
    }

    private func ink(destructive: Bool) -> Color {
        if focused { return destructive ? TVColor.dangerInk : TVColor.ink }
        if destructive { return TVColor.danger }
        return TVColor.primary
    }

    /// Liquid Glass at rest, the system's own where it has it: its rim and sheen are the
    /// system's soft light, so there is no drawn outline (a one-pixel stroke on a 1080p
    /// screen stair-steps around every curve). The option in use is glass tinted brighter;
    /// focus brings the white platter and the lift, as everywhere else.
    @ViewBuilder private func background(lifted: Bool) -> some View {
        ZStack {
            ActionGlass(shape: outline, selected: style.selected)
            outline.fill(TVColor.platter)
                .opacity(focused ? 1 : 0)
                .shadow(color: .black.opacity(lifted ? 0.5 : 0), radius: lifted ? 26 : 0, y: lifted ? 14 : 0)
        }
    }
}

/// The glass under an action: Liquid Glass where the system has it, frosted before.
private struct ActionGlass: View {
    let shape: AnyShape
    let selected: Bool
    @Environment(\.tvReduceTransparency) private var opaque

    var body: some View {
        if #available(tvOS 26.0, *), !opaque {
            Color.clear.glassEffect(selected ? Glass.regular.tint(.white.opacity(0.32)) : Glass.regular, in: shape)
        } else if opaque {
            shape.fill(Color(white: selected ? 0.36 : 0.2))
        } else {
            ZStack {
                shape.fill(.ultraThinMaterial)
                shape.fill(Color.white.opacity(selected ? 0.22 : 0.05))
            }
        }
    }
}

/// An action's symbol in a fixed-width column, so the titles of a stack of actions line up.
private struct TVActionLabelStyle: LabelStyle {
    func makeBody(configuration: Configuration) -> some View {
        HStack(spacing: 22) {
            configuration.icon
                .font(TVType.callout.weight(.semibold))
                .frame(width: 36)
            configuration.title
        }
    }
}

/// Apple's Liquid Glass where the system has it (tvOS 26 and later): the real refracting,
/// light-catching material. On older systems, the graphite glass above.
private struct TVLiquidGlass<S: Shape & InsettableShape>: ViewModifier {
    let shape: S
    @Environment(\.tvReduceTransparency) private var opaque

    func body(content: Content) -> some View {
        if #available(tvOS 26.0, *), !opaque {
            content.glassEffect(.regular, in: shape)
        } else {
            content.modifier(TVGlass(shape: shape, tint: 0.6))
        }
    }
}

extension View {
    /// Liquid Glass behind content, for things that float over the game: the stats, dialogs.
    func tvLiquidGlass(radius: CGFloat) -> some View {
        modifier(TVLiquidGlass(shape: RoundedRectangle(cornerRadius: radius, style: .continuous)))
    }

    /// Liquid Glass in a capsule.
    func tvLiquidGlassCapsule() -> some View {
        modifier(TVLiquidGlass(shape: Capsule()))
    }
}
