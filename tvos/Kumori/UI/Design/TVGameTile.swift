import SwiftUI
import UIKit

// A game on a shelf: its own wide art with its own logo. Under focus it lifts, two lights run
// round its edge, and the logo makes room for its genre and a few lines about it. The rest of
// its row steps back a little. Nothing in the row moves aside, so the tiles stay where the eye
// left them. Home, Library and Search all use it.

/// Which column focus was last in, as the left edge of the tile that had it, shared by the
/// rows of one page. Up and Down land on the tile in the next row nearest that edge, so focus
/// moves straight up and down.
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

/// Where each tile in a row sits, written as they lay out; nothing redraws when it changes.
private final class TVShelfLefts {
    var x: [String: CGFloat] = [:]
    var focused: String?
}

/// Whether anything in a row has focus. Only the shade over each tile reads it.
@Observable private final class TVRowHush {
    var on = false
}

private struct TVRowHushKey: EnvironmentKey {
    static let defaultValue: TVRowHush? = nil
}

private extension EnvironmentValues {
    var tvRowHush: TVRowHush? {
        get { self[TVRowHushKey.self] }
        set { self[TVRowHushKey.self] = newValue }
    }
}

/// A row of game tiles, aligned to the safe edge, with an optional title. Four fill the safe
/// width at default text size, fewer and wider ones at larger sizes.
struct TVTileShelf<Item: Identifiable, Tile: View>: View {
    let title: String?
    let items: [Item]
    /// Builds one tile for an item at the width the shelf works out. Pass the row's focus on
    /// to the tile as its `rowFocus`.
    @ViewBuilder let tile: (Item, CGFloat, FocusState<String?>.Binding) -> Tile

    @Environment(\.tvLayout) private var layout
    @Environment(\.dynamicTypeSize) private var typeSize
    @Environment(\.tvShelfColumn) private var column
    @FocusState private var focused: String?
    @State private var lefts = TVShelfLefts()
    @State private var hush = TVRowHush()

    /// From the top of a row to its tiles, and from their foot to the next row: room for the lift.
    static func clearance(titled: Bool) -> CGFloat {
        (titled ? TVTokens.group : TVTokens.medium) + TVTokens.focusClearance
    }

    var body: some View {
        let width = layout.tileWidth(.landscape, at: typeSize)
        VStack(alignment: .leading, spacing: 0) {
            if let title { TVSectionHeader(title: title) }
            ScrollView(.horizontal) {
                LazyHStack(alignment: .top, spacing: TVTokens.gutter) {
                    ForEach(items) { item in
                        let key = "\(item.id)"
                        tile(item, width, $focused)
                            .onGeometryChange(for: CGFloat.self) { $0.frame(in: .global).minX } action: { x in
                                lefts.x[key] = x
                                // The row is still scrolling it into view.
                                if lefts.focused == key { column?.x = x }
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
        .environment(\.tvRowHush, hush)
        // The column is read inside a modifier, so a move along any row re-evaluates only
        // where each row would land, not every row's tiles.
        .modifier(ShelfLanding(ids: items.map { "\($0.id)" }, column: column, lefts: lefts, focused: $focused))
        .onChange(of: focused) { _, now in
            lefts.focused = now
            hush.on = now != nil
            if let now, let x = lefts.x[now] { column?.x = max(TVTokens.safeX, x) }
        }
    }
}

/// Where Up or Down lands in a row: the tile nearest the column focus came from, the first
/// one when there is none.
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

struct TVGameTile: View {
    let id: String
    let title: String
    /// "Action, Adventure"
    var line: String?
    var summary: String?
    let art: TVArtworkSource
    /// The game's logo. Without one its title is set in its place.
    var logo: URL?
    let width: CGFloat
    var running = false
    /// The row's focus, so the row can say which tile Up or Down lands on.
    var rowFocus: FocusState<String?>.Binding?
    let action: () -> Void

    @Environment(\.tvAmbient) private var ambient
    @Environment(\.tvReduceMotion) private var reduced
    @Environment(\.tvZoomIsHeld) private var held
    @FocusState private var focused: Bool
    @State private var open = false
    /// Its words, cut to what fits. Worked out the first time it is focused, and nil until then:
    /// a tile that is only scrolled past never lays out words.
    @State private var words: String?
    /// This tile on screen, for Link's select: a game can be on two shelves at once.
    @State private var token = UUID().uuidString
    /// Focus has come back to this tile from its game's page, so from here on it opens and
    /// closes with focus alone.
    @State private var returned = false

    private var wantsOpen: Bool { focused || (held && !returned) }

    /// How large it is under focus, and how far it rises.
    static let lift: CGFloat = 1.08
    static let rise: CGFloat = 10

    static func height(for width: CGFloat) -> CGFloat { (width / TVTokens.landscape).rounded() }

    var body: some View {
        Button(action: action) {
            // Every layer follows one animated value, so closing is opening run backwards and
            // it can turn round at any point.
            TileFace(progress: open ? 1 : 0, width: width, height: Self.height(for: width), reduced: reduced,
                     title: title, line: running ? "Still running" : line, running: running,
                     words: words, art: art, logo: logo, lit: open && !held, held: held)
        }
        .buttonStyle(TVPlainTileStyle())
        .focused($focused)
        .modifier(RowFocus(binding: rowFocus, id: id))
        .onChange(of: focused) { _, now in
            if now { ambient?.show(art) }
            // A from a Kumori Link controller opens exactly this tile.
            if now { LinkNavigator.shared.cardFocused(token, action) } else { LinkNavigator.shared.cardUnfocused(token) }
            if now && held { returned = true }
        }
        .onDisappear { LinkNavigator.shared.cardUnfocused(token) }
        // A tile rebuilt while its game's page is open over it (a lazy row recreating it)
        // starts open, so the page still shrinks back into an open tile.
        .onAppear { if wantsOpen && !open { fit(); open = true } }
        .onChange(of: held) { _, _ in returned = false }
        // Open while focused, and while this tile's game page is open over it, so the page
        // shrinks back into the same tile it grew out of.
        .onChange(of: wantsOpen) { _, now in
            if now { fit() }
            withAnimation(reduced ? TVMotion.reducedFade : now ? TVMotion.tileUp : TVMotion.tileDown) { open = now }
        }
        .onChange(of: summary) { _, _ in if words != nil { words = nil; fit() } }
        .accessibilityIdentifier("lockup-\(id)")
        .accessibilityLabel([title, line, running ? "Still running" : nil].compactMap { $0 }.joined(separator: ", "))
    }

    private func fit() {
        guard words == nil else { return }
        words = Self.fitted(summary ?? "", width: width - 2 * TileFace.edge)
    }

    static let lines = 3

    /// As many whole sentences as fit, so it doesn't stop in the middle of one. Where even the
    /// first is too long, or says too little by itself, all of it, cut off with dots.
    static func fitted(_ text: String, width: CGFloat) -> String {
        let font = UIFont.preferredFont(forTextStyle: .caption2)
        func fits(_ s: String) -> Bool {
            let box = (s as NSString).boundingRect(with: CGSize(width: width, height: .greatestFiniteMagnitude),
                                                   options: [.usesLineFragmentOrigin, .usesFontLeading], attributes: [.font: font], context: nil)
            return box.height <= font.lineHeight * (CGFloat(lines) + 0.5)
        }
        if text.isEmpty || fits(text) { return text }
        var kept = ""
        text.enumerateSubstrings(in: text.startIndex..., options: .bySentences) { part, _, _, stop in
            let next = kept + (part ?? "")
            if fits(next.trimmingCharacters(in: .whitespaces)) { kept = next } else { stop = true }
        }
        kept = kept.trimmingCharacters(in: .whitespaces)
        return kept.count >= 30 ? kept : text
    }
}

/// The tile's look at one point between resting (0) and up (1).
private struct TileFace: View, Animatable {
    var progress: CGFloat
    let width: CGFloat
    let height: CGFloat
    let reduced: Bool
    let title: String
    let line: String?
    let running: Bool
    let words: String?
    let art: TVArtworkSource
    let logo: URL?
    let lit: Bool
    let held: Bool

    /// How much room the words take under the logo.
    @State private var room: CGFloat = 0

    static let edge: CGFloat = 24

    var animatableData: CGFloat {
        get { progress }
        set { progress = newValue }
    }

    var body: some View {
        let p = clamp01(progress)
        let shape = RoundedRectangle(cornerRadius: TVTokens.artRadius, style: .continuous)
        // With less motion the logo does not slide: it fades out below and in above.
        let up = reduced ? (p >= 0.5 ? 1 : 0) : progress
        let turn = reduced ? abs(2 * p - 1) : 1
        // The words come up from under the edge right behind the logo, so the two never meet.
        let t = clamp01((p - 0.2) / 0.7)
        let clear = t * t * (3 - 2 * t)
        ZStack(alignment: .bottomLeading) {
            TVArtwork(source: art, title: "", titleOnPlaceholder: false, fill: true)
            Self.shade
            Self.deeper.opacity(p)
            TileName(url: logo, title: title, box: CGSize(width: width, height: height), edge: Self.edge, room: room, up: up)
                .opacity(turn)
            if words != nil {
                about
                    .offset(y: reduced ? 0 : room * (1 - progress))
                    .opacity(clear)
            }
            TileHush(progress: p)
            TVGleam(lit: lit, radius: TVTokens.artRadius, sudden: held)
        }
        .frame(width: width, height: height)
        .clipShape(shape)
        // Lifted by its shadow and its size. The shadow is cast by a plain shape underneath,
        // never by the picture.
        .background {
            shape.fill(Color.black)
                .shadow(color: .black.opacity(0.7 * p), radius: 32, y: 24)
                .opacity(p > 0.001 ? 1 : 0)
        }
        .scaleEffect(1 + (TVGameTile.lift - 1) * progress)
        .offset(y: -TVGameTile.rise * progress)
    }

    private var about: some View {
        VStack(alignment: .leading, spacing: 4) {
            if let line, !line.isEmpty {
                Text(line)
                    .font(TVType.detail.weight(.semibold))
                    .foregroundStyle(running ? TVColor.primary : TVColor.secondary)
                    .lineLimit(1)
            }
            if let words, !words.isEmpty {
                Text(words)
                    .font(TVType.detail)
                    .foregroundStyle(TVColor.primary)
                    .lineLimit(TVGameTile.lines)
            }
        }
        .frame(width: width - 2 * Self.edge, alignment: .leading)
        .fixedSize(horizontal: false, vertical: true)
        .onGeometryChange(for: CGFloat.self) { $0.size.height } action: { h in room = h > 0 ? h + 12 : 0 }
        .padding(.leading, Self.edge)
        .padding(.bottom, Self.edge - 4)
        .accessibilityHidden(true)
    }

    // MARK: Shade

    /// Under the logo at rest, and what comes on top of it to carry the words.
    private static let shade = gradient { dark($0, 0.8, 0.72) }
    private static let deeper = gradient { u in 1 - (1 - dark(u, 1, 1.42)) / (1 - dark(u, 0.8, 0.72)) }

    /// How dark it is this far up the tile, `deep` being how far up the shade reaches.
    private static func dark(_ up: CGFloat, _ strength: CGFloat, _ deep: CGFloat) -> CGFloat {
        let t = clamp01(up / deep)
        return strength * 0.86 * (1 - t * t * (3 - 2 * t))
    }

    private static func gradient(_ dark: (CGFloat) -> CGFloat) -> LinearGradient {
        let stops = (0...12).map { i -> Gradient.Stop in
            let up = CGFloat(i) / 12
            return .init(color: .black.opacity(Double(max(0, dark(up)))), location: up)
        }
        return LinearGradient(stops: stops, startPoint: .bottom, endPoint: .top)
    }
}

/// The game's logo at the foot of its tile, or its title. It goes up by `room` as `up` goes to 1,
/// and a tall one draws in a little where the words leave it less room.
private struct TileName: View {
    let url: URL?
    let title: String
    let box: CGSize
    let edge: CGFloat
    let room: CGFloat
    let up: CGFloat

    @Environment(\.tvReduceMotion) private var reduced
    @State private var image: UIImage?
    @State private var shown = false
    @State private var missing = false

    init(url: URL?, title: String, box: CGSize, edge: CGFloat, room: CGFloat, up: CGFloat) {
        self.url = url
        self.title = title
        self.box = box
        self.edge = edge
        self.room = room
        self.up = up
        let ready = url.flatMap { TVLogos.shared.image($0) }
        _image = State(initialValue: ready)
        _shown = State(initialValue: ready != nil)
        _missing = State(initialValue: url.map { TVLogos.shared.isUnusable($0) } ?? true)
    }

    var body: some View {
        ZStack(alignment: .bottomLeading) {
            Color.clear
            if let image = image ?? url.flatMap({ TVLogos.shared.image($0) }) {
                let size = Self.size(image.size, in: box)
                let fits = min(1, (box.height - 2 * edge - room) / max(1, size.height))
                Image(uiImage: image)
                    .resizable()
                    .frame(width: size.width, height: size.height)
                    .scaleEffect(1 - up * (1 - max(0.2, fits)), anchor: .bottomLeading)
                    .padding(edge)
                    .opacity(shown ? 1 : 0)
                    .animation(reduced ? TVMotion.reducedFade : .easeOut(duration: 0.22), value: shown)
            } else if missing {
                Text(title)
                    .font(TVType.callout.weight(.semibold))
                    .foregroundStyle(TVColor.primary)
                    .lineLimit(2)
                    .minimumScaleFactor(0.8)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.horizontal, edge)
                    .padding(.bottom, edge - 4)
            }
        }
        .offset(y: -room * up)
        .accessibilityHidden(true)
        .task(id: url) {
            guard let url else { image = nil; missing = true; return }
            if let ready = TVLogos.shared.image(url) { image = ready; shown = true; missing = false; return }
            shown = false
            let got = await TVLogos.shared.load(url)
            if Task.isCancelled { return }
            image = got
            missing = got == nil
            shown = got != nil
        }
        // A lazy grid keeps the state of every tile it has made. Out of sight, only the cache
        // holds the logo, so a long library doesn't keep them all.
        .onDisappear { image = nil }
    }

    /// As much of the tile for each, whatever its shape.
    static func size(_ logo: CGSize, in box: CGSize) -> CGSize {
        guard logo.width > 0, logo.height > 0 else { return .zero }
        let shape = logo.width / logo.height
        let width = min((box.width * box.height * 0.125 * shape).squareRoot(), box.width * 0.62, box.height * 0.36 * shape)
        return CGSize(width: width, height: width / shape)
    }
}

/// The other tiles of a row step back while one of them has focus.
private struct TileHush: View {
    let progress: CGFloat
    @Environment(\.tvRowHush) private var row
    @Environment(\.tvReduceMotion) private var reduced

    var body: some View {
        let on = row?.on ?? false
        Color.black
            .opacity(on ? 0.26 : 0)
            .animation(reduced ? TVMotion.reducedFade : .easeInOut(duration: 0.35), value: on)
            .opacity(1 - progress)
            .allowsHitTesting(false)
    }
}

/// Ties a tile to its row's focus, when it has a row.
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

/// No system focus treatment: the tile draws its own. It gives a little under a press.
private struct TVPlainTileStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        Pressed(configuration: configuration)
    }

    private struct Pressed: View {
        let configuration: ButtonStyleConfiguration
        @Environment(\.tvReduceMotion) private var reduced

        var body: some View {
            configuration.label
                .scaleEffect(configuration.isPressed && !reduced ? 0.972 : 1)
                .animation(reduced ? TVMotion.reducedFade : configuration.isPressed ? .spring(duration: 0.16, bounce: 0) : .spring(response: 0.36, dampingFraction: 0.55),
                           value: configuration.isPressed)
        }
    }
}
