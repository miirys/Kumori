import SwiftUI

// The Home shelves' card, as on Kumori for Android: a poster at rest that, under focus,
// opens sideways into a wide banner with the game's title, its store and genre, and a few
// lines about it. Its neighbours make room as it opens, so the row moves as one.

/// Which column focus was last in, as the left edge of the card that had it, shared by the
/// rows of one page. Up and Down land on the card in the next row nearest that edge, so focus
/// moves straight up and down instead of drifting toward the middle of an opened card.
@Observable final class TVShelfColumn {
    var x: CGFloat?
}

private struct TVShelfColumnKey: EnvironmentKey {
    static let defaultValue: TVShelfColumn? = nil
}

extension EnvironmentValues {
    var tvShelfColumn: TVShelfColumn? {
        get { self[TVShelfColumnKey.self] }
        set { self[TVShelfColumnKey.self] = newValue }
    }
}

/// Where each card in a row sits, written as they lay out; nothing redraws when it changes.
private final class TVShelfLefts {
    var x: [String: CGFloat] = [:]
    var width: [String: CGFloat] = [:]
    /// The card focus reached from another row, while it opens.
    var arriving: String?
}

/// A card's left edge and width on screen.
private struct TVCardSpan: Equatable {
    let x: CGFloat
    let width: CGFloat
}

/// A row of expanding cards, aligned to the safe edge, with an optional title.
struct TVExpandingShelf<Item: Identifiable, Card: View>: View {
    let title: String?
    let items: [Item]
    /// Builds one card for an item at the poster width the shelf works out. Pass the row's
    /// focus on to the card as its `rowFocus`.
    @ViewBuilder let card: (Item, CGFloat, FocusState<String?>.Binding) -> Card

    @Environment(\.tvLayout) private var layout
    @Environment(\.dynamicTypeSize) private var typeSize
    @Environment(\.tvShelfColumn) private var column
    @Environment(\.tvReduceMotion) private var reduced
    @FocusState private var focused: String?
    @State private var lefts = TVShelfLefts()

    var body: some View {
        let width = TVExpandingCard.posterWidth(in: layout, at: typeSize)
        ScrollViewReader { proxy in
            VStack(alignment: .leading, spacing: 0) {
                if let title { TVSectionHeader(title: title) }
                ScrollView(.horizontal) {
                    LazyHStack(alignment: .top, spacing: TVExpandingCard.gap) {
                        ForEach(items) { item in
                            let key = "\(item.id)"
                            card(item, width, $focused)
                                .onGeometryChange(for: TVCardSpan.self) {
                                    let f = $0.frame(in: .global)
                                    return TVCardSpan(x: f.minX, width: f.width)
                                } action: { span in
                                    lefts.x[key] = span.x
                                    lefts.width[key] = span.width
                                    // Opening at the end of the row, it is held at the safe edge
                                    // as it grows, so it opens leftwards instead of off screen.
                                    if lefts.arriving == key, span.x + span.width > layout.width - TVTokens.safeX + 1 {
                                        pin(item.id, width: span.width, proxy)
                                    }
                                }
                        }
                    }
                    .padding(.horizontal, TVTokens.safeX)
                    .padding(.top, title == nil ? TVTokens.medium : TVTokens.group)
                    .padding(.bottom, TVTokens.focusClearance)
                }
                .scrollIndicators(.hidden)
                .scrollClipDisabled()
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .focusSection()
            // The column is read inside a modifier, so a move along any row re-evaluates only
            // where each row would land, not every row's cards: before, every focus move on Home
            // rebuilt every shelf on the page.
            .modifier(ShelfLanding(ids: items.map { "\($0.id)" }, column: column, lefts: lefts, focused: $focused))
            .onChange(of: focused) { was, now in
                // Along a row the system scrolls the card into view itself.
                lefts.arriving = was == nil ? now : nil
                guard let now, let x = lefts.x[now] else { return }
                // Moving right, the card on the left is still open and about to close, which
                // brings this one back by that much. Taken as it stands, the next Down landed
                // a card or two to the right.
                let closing = was.flatMap { lefts.x[$0] }.map { $0 < x } ?? false
                column?.x = max(TVTokens.safeX, closing ? x - (TVExpandingCard.openWidth(for: width) - width) : x)
            }
            // Again once the card is open and the row has stopped scrolling: where it really is.
            .task(id: focused) {
                guard let now = focused else { return }
                try? await Task.sleep(for: .milliseconds(480))
                // Opening can take longer on a busy Apple TV. Scrolled to its place while still
                // narrow, the last card of a row then grew past the edge of the screen.
                let open = TVExpandingCard.openWidth(for: width)
                var waited = 0
                while !Task.isCancelled, waited < 30, let w = lefts.width[now], w < open - 1 {
                    try? await Task.sleep(for: .milliseconds(50))
                    waited += 1
                }
                guard !Task.isCancelled, let x = lefts.x[now] else { return }
                column?.x = settle(now, at: x, width: width, proxy)
            }
        }
    }

    /// A backstop once the card is open: if it still runs off the right edge, brings it fully
    /// on screen. Returns where its left edge ends up.
    private func settle(_ key: String, at x: CGFloat, width: CGFloat, _ proxy: ScrollViewProxy) -> CGFloat {
        let open = TVExpandingCard.openWidth(for: width)
        guard x + open > layout.width - TVTokens.safeX / 2,
              let item = items.first(where: { "\($0.id)" == key }) else { return x }
        withAnimation(reduced ? TVMotion.reducedFade : TVMotion.cardOpen) { pin(item.id, width: open, proxy) }
        return layout.width - TVTokens.safeX - open
    }

    /// Scrolls the row so that a card this wide ends on the safe edge.
    private func pin(_ id: Item.ID, width: CGFloat, _ proxy: ScrollViewProxy) {
        guard layout.width > width else { return }
        proxy.scrollTo(id, anchor: UnitPoint(x: (layout.width - TVTokens.safeX - width) / (layout.width - width), y: 0.5))
    }
}

/// Where Up or Down lands in a row: the card nearest the column focus came from, the first
/// card when there is none.
private struct ShelfLanding: ViewModifier {
    let ids: [String]
    let column: TVShelfColumn?
    let lefts: TVShelfLefts
    let focused: FocusState<String?>.Binding

    func body(content: Content) -> some View {
        content.defaultFocus(focused, landing, priority: .userInitiated)
    }

    private var landing: String? {
        let first = ids.first
        guard let x = column?.x else { return first }
        return ids.min { abs((lefts.x[$0] ?? .infinity) - x) < abs((lefts.x[$1] ?? .infinity) - x) } ?? first
    }
}

struct TVExpandingCard: View {
    let id: String
    let title: String
    /// Store and genre: "Steam, Action".
    var line: String?
    var summary: String?
    let poster: TVArtworkSource
    let wide: TVArtworkSource
    /// The poster width; the card is this wide at rest.
    let width: CGFloat
    var running = false
    /// What the page background shows while this has focus.
    var backdrop: TVArtworkSource?
    /// The row's focus, so the row can say which card Up or Down lands on.
    var rowFocus: FocusState<String?>.Binding?
    let action: () -> Void

    @Environment(\.tvAmbient) private var ambient
    @Environment(\.tvReduceMotion) private var reduced
    @Environment(\.tvZoomIsHeld) private var held
    @FocusState private var focused: Bool
    @State private var open = false
    /// The card has been focused (or held open) at least once, so its wide picture is in
    /// the tree. A card that has only ever rested as a poster never fetches or decodes its
    /// wide picture: a row of resting cards keeps one picture each instead of two, which is
    /// most of what scrolling quickly through Library used to decode.
    @State private var warm = false
    /// The wide picture is decoded and ready. Until it is, the poster stays over it, so a
    /// card whose wide picture is still on its way never fades to black.
    @State private var wideReady = false
    /// Which try at the wide picture this is. One that failed is tried again the next time
    /// the card opens.
    @State private var wideTry = 0
    @State private var wideFailed = false
    /// This card on screen, for Link's select: a game can be on two shelves at once.
    @State private var token = UUID().uuidString
    /// Focus has come back to this card from its game's page, so from here on it opens and
    /// closes with focus alone. Held open any longer, it stayed wide beside the next card and
    /// the row jumped when it let go.
    @State private var returned = false

    private var wantsOpen: Bool { focused || (held && !returned) }

    /// Seven posters across the safe width at default text size, fewer at larger sizes.
    static func posterWidth(in layout: TVLayout, at size: DynamicTypeSize) -> CGFloat {
        let columns = size.isAccessibilitySize ? 4 : (size > .large ? 5 : 7)
        let gaps = CGFloat(columns - 1) * gap
        return ((layout.contentWidth - gaps) / CGFloat(columns)).rounded(.down)
    }

    static let gap: CGFloat = 36

    /// How wide a card with this poster width opens.
    static func openWidth(for width: CGFloat) -> CGFloat { (posterHeight(for: width) * 16 / 9).rounded() }
    private static func posterHeight(for width: CGFloat) -> CGFloat { (width / TVTokens.poster).rounded() }

    private var height: CGFloat { Self.posterHeight(for: width) }
    private var openWidth: CGFloat { Self.openWidth(for: width) }
    private var shape: RoundedRectangle { RoundedRectangle(cornerRadius: TVTokens.artRadius, style: .continuous) }

    var body: some View {
        Button(action: action) {
            // Every layer follows one animated value, the card's openness, so opening and
            // closing are exact reverses of each other at any speed, and turning back halfway
            // just runs the same frames backwards. Nothing has a timing or delay of its own,
            // so no layer can snap ahead of the frame or lag behind it.
            CardMorph(progress: open ? 1 : 0, width: width, openWidth: openWidth, height: height,
                      reduced: reduced, wide: wide, showsWide: warm || open, wideTry: wideTry, wideReady: wideReady, poster: poster, title: title,
                      shade: shade, info: info)
        }
        .buttonStyle(TVPlainCardStyle())
        .focused($focused)
        .modifier(RowFocus(binding: rowFocus, id: id))
        .onChange(of: focused) { _, now in
            if now { ambient?.show(backdrop ?? wide) }
            // A from a Kumori Link controller opens exactly this card.
            if now { LinkNavigator.shared.cardFocused(token, action) } else { LinkNavigator.shared.cardUnfocused(token) }
        }
        .onDisappear { LinkNavigator.shared.cardUnfocused(token) }
        // A card rebuilt while its game's page is open over it (a lazy row recreating it)
        // starts open, so the page still shrinks back into an open card.
        .onAppear { if wantsOpen && !open { open = true; warm = true } }
        .onChange(of: focused) { _, now in if now && held { returned = true } }
        .onChange(of: held) { _, _ in returned = false }
        // Open while focused, and while this card's game page is open over it, so the page
        // shrinks back into the same open card it grew out of.
        .onChange(of: wantsOpen) { _, now in
            if now {
                warm = true
                if wideFailed { wideFailed = false; wideTry += 1 }
            }
            // In one transaction, so the cards beside this one move with it.
            withAnimation(reduced ? TVMotion.reducedFade : TVMotion.cardOpen) {
                open = now
            }
        }
        // Other art for the same game, after the library was read again: not ready yet.
        .onChange(of: wide) { _, _ in
            wideReady = false
            wideFailed = false
            wideTry += 1
        }
        .task(id: WideTry(warm: warm, count: wideTry)) {
            guard warm, !wideReady else { return }
            // With no wide picture the poster stays: it used to fade out over nothing. A game
            // with neither turns into the plain panel, so its name isn't there twice.
            if wide == .missing, poster != .missing { return }
            guard let url = wide.remoteURL else { wideReady = true; return }
            if TVImageCache.shared.image(url) != nil { wideReady = true; return }
            let got = await TVImageCache.shared.load(url)
            guard !Task.isCancelled else { return }
            guard got != nil else { wideFailed = true; return }
            withAnimation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.25)) { wideReady = true }
        }
        .accessibilityIdentifier("lockup-\(id)")
        .accessibilityLabel([title, line, running ? "Still running" : nil].compactMap { $0 }.joined(separator: ", "))
    }

    private struct WideTry: Hashable {
        let warm: Bool
        let count: Int
    }

    /// Darkness rising from the bottom and in from the left, under the words.
    private var shade: some View {
        ZStack {
            LinearGradient(stops: [
                .init(color: .black.opacity(0.88), location: 0),
                .init(color: .black.opacity(0.5), location: 0.42),
                .init(color: .clear, location: 0.78),
            ], startPoint: .bottom, endPoint: .top)
            LinearGradient(stops: [
                .init(color: .black.opacity(0.45), location: 0),
                .init(color: .clear, location: 0.6),
            ], startPoint: .leading, endPoint: .trailing)
        }
        .allowsHitTesting(false)
    }

    /// Title, store and genre, and the summary.
    private var info: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title)
                .font(TVType.section)
                .foregroundStyle(TVColor.primary)
                .lineLimit(1)
                .minimumScaleFactor(0.8)
            if let sub = running ? "Still running" : line,
               !sub.isEmpty {
                Text(sub)
                    .font(TVType.detail.weight(.semibold))
                    .foregroundStyle(running ? TVColor.primary : TVColor.secondary)
                    .lineLimit(1)
            }
            if let summary, !summary.isEmpty {
                Text(summary)
                    .font(TVType.detail)
                    .foregroundStyle(TVColor.secondary)
                    .lineLimit(2)
                    .padding(.top, 8)
            }
        }
        .frame(maxWidth: openWidth * 0.7, alignment: .leading)
        .padding(.horizontal, 30)
        .padding(.bottom, 26)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomLeading)
        .shadow(color: .black.opacity(0.5), radius: 10)
        .accessibilityHidden(true)
    }
}

/// The card's look at one point between poster (0) and open banner (1).
private struct CardMorph<Shade: View, Info: View>: View, Animatable {
    var progress: CGFloat
    let width: CGFloat
    let openWidth: CGFloat
    let height: CGFloat
    let reduced: Bool
    let wide: TVArtworkSource
    /// The wide picture is in the tree. Off for a card that has never opened.
    let showsWide: Bool
    let wideTry: Int
    let wideReady: Bool
    let poster: TVArtworkSource
    let title: String
    let shade: Shade
    let info: Info

    var animatableData: CGFloat {
        get { progress }
        set { progress = newValue }
    }

    var body: some View {
        let p = min(1, max(0, progress))
        let w = width + (openWidth - width) * progress
        let shape = RoundedRectangle(cornerRadius: TVTokens.artRadius, style: .continuous)
        // Both pictures fill the card's current shape at every frame, so the picture grows
        // and narrows with the frame instead of snapping to its new size. The wide picture is
        // solid underneath the whole time the card isn't at rest, and the poster dissolves
        // into it over the middle of the morph (and back out of it, closing), so the card is
        // never see-through and never without a picture.
        let t = min(1, max(0, (p - 0.12) / 0.5))
        let posterOpacity = wideReady ? 1 - t * t * (3 - 2 * t) : 1
        // The words arrive over the last part, out of a soft blur, and leave first.
        let words = min(1, max(0, (p - 0.55) / 0.45))
        // Every layer stays in the tree (hidden ones at zero opacity, which the renderer
        // skips), so no picture is ever reloaded mid-morph and flashes.
        ZStack(alignment: .leading) {
            if showsWide {
                // Arrives whole, behind the poster. Fading in while the poster faded out over
                // it let the black card through.
                TVArtwork(source: wide, title: "", titleOnPlaceholder: false, fill: true, placeholder: wide == .missing, fades: false)
                    .id(wideTry)
                    .transaction { $0.animation = nil }
                    .frame(width: max(1, w), height: height)
                    .clipped()
                    .opacity(p > 0.001 ? 1 : 0)
            }
            TVArtwork(source: poster, title: title, shape: .poster, fill: true)
                .frame(width: max(1, w), height: height)
                .clipped()
                .opacity(posterOpacity)
            shade
                .frame(width: max(0, w), height: height)
                .opacity(p)
            info
                .frame(width: openWidth, height: height, alignment: .bottomLeading)
                .frame(width: max(0, w), height: height, alignment: .bottomLeading)
                .clipped()
                .blur(radius: reduced || words > 0.99 ? 0 : 10 * (1 - words))
                .opacity(words)
        }
        .frame(width: max(0, w), height: height, alignment: .leading)
        .clipShape(shape)
        // Lifted by its shadow and a touch of scale, with no outline or sheen. The shadow is
        // cast by a plain shape underneath, never by the pictures.
        .background {
            shape.fill(Color.black)
                .shadow(color: .black.opacity(0.55 * p), radius: 30, y: 18)
                .opacity(p > 0.001 ? 1 : 0)
        }
        .scaleEffect(reduced ? 1 : 1 + 0.04 * progress, anchor: .leading)
    }
}

/// Ties a card to its row's focus, when it has a row.
private struct RowFocus: ViewModifier {
    let binding: FocusState<String?>.Binding?
    let id: String

    func body(content: Content) -> some View {
        if let binding {
            content.focused(binding, equals: id)
        } else {
            content
        }
    }
}

/// No system focus treatment: the card draws its own.
private struct TVPlainCardStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        Pressed(configuration: configuration)
    }

    private struct Pressed: View {
        let configuration: ButtonStyleConfiguration
        @Environment(\.tvReduceMotion) private var reduced

        var body: some View {
            configuration.label
                .opacity(configuration.isPressed ? 0.86 : 1)
                .animation(reduced ? TVMotion.reducedFade : .spring(duration: 0.2, bounce: 0), value: configuration.isPressed)
        }
    }
}
