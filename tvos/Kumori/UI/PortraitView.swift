import SwiftUI

/// The account's round picture, or its initials. Every one on screen reads the same choice, and
/// a picture is only chosen once it is in memory, so all of them change in the same frame.
struct TVPortrait: View {
    /// Lighter than the fill of the category that is open, so its circle can still be seen there.
    static let fill = Color(white: 0.27)
    let size: CGFloat
    @EnvironmentObject private var app: AppModel
    @EnvironmentObject private var settings: Settings

    var body: some View {
        let picture = (app.profile?.userId).flatMap { settings.portraits[$0] }
        ZStack {
            Circle().fill(Self.fill)
            if let picture {
                TVArtwork(source: TVArtworkSource(picture), title: "", titleOnPlaceholder: false, fill: true, placeholder: false, fades: false)
            } else {
                Text(Self.initials(app.profile?.name))
                    .font(.system(size: size * 0.38, weight: .semibold))
                    .foregroundStyle(TVColor.primary)
            }
        }
        .frame(width: size, height: size)
        .clipShape(Circle())
        .accessibilityHidden(true)
    }

    /// "Sky Tester" as "ST".
    static func initials(_ name: String?) -> String {
        let words = (name ?? "").split(separator: " ")
        let letters = [words.first, words.count > 1 ? words.last : nil].compactMap { $0?.first }
        return String(letters).uppercased()
    }
}

/// Settings › Account › Choose Picture: the art of the player's own games, since an Apple TV has
/// no pictures of theirs. It can be chosen with a remote and needs no other device.
struct PicturePage: View {
    @EnvironmentObject private var app: AppModel
    @EnvironmentObject private var settings: Settings
    @Environment(\.settingsNav) private var nav
    /// The one being fetched, so a later choice doesn't race it, on this page or the next.
    @MainActor private static var fetching: Task<Void, Never>?

    private static let columns = 6

    /// Every picture once: a game owned on two stores is in the library twice.
    private var pictures: [(title: String, address: String)] {
        var seen = Set<String>()
        return app.libraryAToZ.compactMap { g in
            guard let art = g.boxArt ?? g.banner, seen.insert(art).inserted else { return nil }
            return (g.title, art.replacingOccurrences(of: "w=720", with: "w=360"))
        }
    }

    private var chosen: String? { (app.profile?.userId).flatMap { settings.portraits[$0] } }

    var body: some View {
        ScrollView(.vertical) {
            VStack(alignment: .leading, spacing: SettingsMetrics.groupGap) {
                Text("Picture")
                    .font(TVType.section)
                    .foregroundStyle(TVColor.primary)
                    .accessibilityAddTraits(.isHeader)
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 28), count: Self.columns), spacing: 32) {
                    Button { choose(nil) } label: {
                        PictureFace(chosen: chosen == nil) {
                            ZStack {
                                TVPortrait.fill
                                Text(TVPortrait.initials(app.profile?.name)).font(TVType.section)
                            }
                        }
                    }
                    .buttonStyle(PictureStyle())
                    .settingsFocus(.choice(0))
                    .accessibilityLabel("Initials")
                    .accessibilityAddTraits(chosen == nil ? .isSelected : [])
                    .accessibilityIdentifier("picture-none")
                    ForEach(Array(pictures.enumerated()), id: \.element.address) { i, picture in
                        Button { choose(picture.address) } label: {
                            PictureFace(chosen: chosen == picture.address) {
                                TVArtwork(source: TVArtworkSource(picture.address), title: "", titleOnPlaceholder: false, fill: true)
                            }
                        }
                        .buttonStyle(PictureStyle())
                        .settingsFocus(.choice(i + 1))
                        .accessibilityLabel(picture.title)
                        .accessibilityAddTraits(chosen == picture.address ? .isSelected : [])
                        .accessibilityIdentifier("picture-\(i)")
                    }
                }
            }
            .padding(.horizontal, SettingsMetrics.paneInsetX)
            .padding(.vertical, SettingsMetrics.paneInsetTop)
        }
        .scrollClipDisabled()
        .task {
            // The picture in use has focus when the page opens, as on every page of choices.
            guard let nav else { return }
            let mine = nav.page()
            let at = chosen.flatMap { c in pictures.firstIndex { $0.address == c }.map { $0 + 1 } } ?? 0
            for wait in [80, 160, 320, 400] {
                try? await Task.sleep(for: .milliseconds(wait))
                if Task.isCancelled || nav.page() != mine { return }
                if case .choice? = nav.focus.wrappedValue { return }
                nav.focus.wrappedValue = .choice(at)
            }
        }
    }

    private func choose(_ address: String?) {
        guard let user = app.profile?.userId else { return }
        Self.fetching?.cancel()
        Self.fetching = Task { @MainActor in
            if let address, let url = TVArtworkSource(address).remoteURL, await TVImageCache.shared.load(url) == nil { return }
            if !Task.isCancelled { settings.portraits[user] = address }
        }
    }
}

/// A round picture to choose, with a tick on the one in use.
private struct PictureFace<Picture: View>: View {
    let chosen: Bool
    @ViewBuilder let picture: () -> Picture

    var body: some View {
        Color.clear
            .aspectRatio(1, contentMode: .fit)
            .overlay { picture() }
            .clipShape(Circle())
            .overlay(alignment: .bottomTrailing) {
                if chosen {
                    Image(systemName: "checkmark.circle.fill")
                        .font(TVType.shelf)
                        .symbolRenderingMode(.palette)
                        .foregroundStyle(TVColor.ink, Color.white)
                }
            }
    }
}

/// Lifts under focus with the lights in its edge, like a game's tile.
private struct PictureStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View { Face(configuration: configuration) }

    private struct Face: View {
        let configuration: ButtonStyleConfiguration
        @Environment(\.isFocused) private var focused
        @Environment(\.tvReduceMotion) private var reduced

        var body: some View {
            configuration.label
                .overlay { TVGleam(lit: focused, radius: 400) }
                .contentShape(Circle())
                .background {
                    Circle().fill(Color.black).shadow(color: .black.opacity(focused ? 0.6 : 0), radius: 26, y: 16)
                        .opacity(focused ? 1 : 0)
                }
                .scaleEffect(focused ? (configuration.isPressed ? 1.06 : 1.12) : 1)
                .animation(reduced ? TVMotion.reducedFade : focused ? TVMotion.tileUp : TVMotion.tileDown, value: focused)
                .zIndex(focused ? 1 : 0)
        }
    }
}
