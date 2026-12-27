import SwiftUI

/// The menu's Overlay tab: filters over the picture and the profiles that keep them. The picture
/// stands in a frame beside the menu meanwhile, so every change is seen whole.
struct StreamOverlayTab: View {
    enum Page: Equatable {
        case main, profiles, add, rename, copy, paste

        /// The row that opens it, where Back returns to.
        var origin: String {
            switch self {
            case .add: return "overlay-add"
            default: return "overlay-profile"
            }
        }
    }

    @ObservedObject var filters: PictureFilters
    @Binding var page: Page
    let focus: FocusState<String?>.Binding
    let land: (String) -> Void
    /// The filter whose sliders are out.
    @State private var open: String?
    @State private var text = ""
    @State private var refused = false
    @State private var askErase = false
    @Environment(\.tvReduceMotion) private var reduced

    private var book: FilterBook { filters.book }

    var body: some View {
        switch page {
        case .main: main
        case .profiles: profiles
        case .add: add
        case .rename: rename
        case .copy: copy
        case .paste: paste
        }
    }

    private func go(_ to: Page, _ id: String) {
        text = to == .rename ? book.profile.name : ""
        refused = false
        page = to
        land(id)
    }

    private func row(_ id: String, _ title: String, value: String? = nil, mark: String? = nil, chosen: Bool = false,
                     ending: Bool = false, _ run: @escaping () -> Void) -> some View {
        Button(action: run) { StreamRowLabel(title: title, value: value, mark: mark) }
            .buttonStyle(StreamRowStyle(chosen: chosen, ending: ending))
            .focused(focus, equals: id)
            .accessibilityValue(value ?? "")
            .accessibilityIdentifier(id)
    }

    private func done(_ id: String, _ title: String, _ run: @escaping () -> Void) -> some View {
        Button(action: run) { Text(title) }
            .buttonStyle(StreamRowStyle(alignment: .center, chosen: true))
            .focused(focus, equals: id)
            .accessibilityIdentifier(id)
    }

    // MARK: The filters

    @ViewBuilder private var main: some View {
        row("overlay-on", "Show Overlay", value: book.on ? "On" : "Off") { filters.edit { $0.on.toggle() } }
        row("overlay-profile", "Profile", value: book.profile.name, mark: "chevron.right") { go(.profiles, "profile-\(book.at)") }
        if book.on, book.stack.contains(where: \.on) {
            row("overlay-compare", "Compare", value: filters.bare ? "Without Filters" : "With Filters") { filters.bare.toggle() }
        }
        if let words = note {
            Text(words)
                .font(TVType.caption)
                .foregroundStyle(StreamInk.felt)
                .fixedSize(horizontal: false, vertical: true)
                .padding(.horizontal, 24)
                .padding(.vertical, 12)
                .accessibilityIdentifier("overlay-note")
        }
        StreamHeading(text: "Filters")
        if book.stack.isEmpty {
            VStack(alignment: .leading, spacing: 6) {
                Text("No Filters Yet")
                    .font(TVType.body.weight(.semibold))
                    .foregroundStyle(TVColor.primary)
                Text("Add one and see at once what it does to the game.")
                    .font(TVType.caption)
                    .foregroundStyle(.streamSoft)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .padding(.horizontal, 24)
            .padding(.vertical, 14)
        }
        ForEach(book.stack) { f in
            row("filter-\(f.id)", f.kind.title, value: f.on ? nil : "Off", mark: open == f.id ? "chevron.up" : "chevron.down", chosen: open == f.id) {
                withAnimation(reduced ? TVMotion.reducedFade : .spring(response: 0.42, dampingFraction: 0.88)) { open = open == f.id ? nil : f.id }
            }
            if open == f.id { sliders(f).transition(.opacity) }
        }
        if !book.missing.isEmpty {
            row("overlay-add", "Add Filter") { go(.add, "add-\(book.missing[0].id)") }
        }
    }

    /// Why the filters can't be seen as they should, if so.
    private var note: String? {
        guard book.on, book.stack.contains(where: \.on) else { return nil }
        switch filters.trouble {
        case .unable: return "This stream\u{2019}s picture can\u{2019}t be shown with filters"
        case .slow: return "This Apple TV can\u{2019}t draw these filters at full speed. Fewer filters or a lower resolution help."
        case nil: return nil
        }
    }

    @ViewBuilder private func sliders(_ f: PictureFilter) -> some View {
        ForEach(f.kind.sliders, id: \.id) { s in
            let v = f.value(s), whole = s.to - s.from
            StreamSlider(title: s.title, value: s.said(v), share: (v - s.from) / whole, rest: s.from < 0 ? (s.rest - s.from) / whole : 0,
                         hue: s.hue, id: "slider-\(f.id)-\(s.id)", focus: focus) { by in
                filters.edit {
                    // Moving a slider of a filter that is off is asking to see it.
                    $0.setOn(f.id, true)
                    $0.set(f.id, s.id, v + Double(by) * s.stride)
                }
            }
        }
        HStack(spacing: 6) {
            small("switch-\(f.id)", f.on ? "Turn Off" : "Turn On") { filters.edit { $0.setOn(f.id, !f.on) } }
            small("reset-\(f.id)", "Reset") { filters.edit { $0.reset(f.id) } }
            small("remove-\(f.id)", "Remove", ending: true) {
                let list = book.stack.map(\.id), i = list.firstIndex(of: f.id) ?? 0
                open = nil
                filters.edit { $0.remove(f.id) }
                land(i + 1 < list.count ? "filter-\(list[i + 1])" : "overlay-add")
            }
        }
        .focusSection()
        .padding(.bottom, 10)
    }

    private func small(_ id: String, _ title: String, ending: Bool = false, _ run: @escaping () -> Void) -> some View {
        Button(action: run) { Text(title) }
            .buttonStyle(StreamRowStyle(height: 64, alignment: .center, ending: ending))
            .focused(focus, equals: id)
            .accessibilityIdentifier(id)
    }

    @ViewBuilder private var add: some View {
        StreamHeading(text: "Add Filter")
        ForEach(book.missing, id: \.id) { k in
            row("add-\(k.id)", k.title) {
                filters.edit { $0.add(k.id) }
                open = k.id
                page = .main
                land("slider-\(k.id)-\(k.sliders[0].id)")
            }
        }
    }

    // MARK: Profiles

    @ViewBuilder private var profiles: some View {
        StreamHeading(text: "Profiles")
        ForEach(Array(book.profiles.enumerated()), id: \.offset) { i, p in
            row("profile-\(i)", p.name, mark: i == book.at ? "checkmark" : nil) {
                open = nil
                filters.edit { $0.pick(i) }
            }
        }
        if !book.full {
            row("profile-new", "New Profile") {
                open = nil
                filters.edit { _ = $0.create() }
                land("profile-\(book.at)")
            }
            row("profile-import", "Import") { go(.paste, "paste-field") }
        }
        StreamHeading(text: book.profile.name)
        row("profile-export", "Export") { go(.copy, "copy-done") }
        row("profile-rename", "Rename") { go(.rename, "rename-field") }
        if book.profiles.count > 1 {
            row("profile-erase", "Delete Profile", ending: true) { askErase = true }
                .alert("Delete \(book.profile.name)?", isPresented: $askErase) {
                    Button("Delete", role: .destructive) {
                        open = nil
                        filters.edit { $0.erase($0.at) }
                        land("profile-\(book.at)")
                    }
                    Button("Cancel", role: .cancel) {}
                } message: {
                    Text("Its filters and what they are set to will be lost.")
                }
        }
    }

    // The Apple TV's own keyboard takes the text, and with it a phone's.
    private func field(_ prompt: String, _ id: String, done: @escaping () -> Void) -> some View {
        TextField(prompt, text: $text)
            .textInputAutocapitalization(.never)
            .autocorrectionDisabled()
            .onSubmit(done)
            .focused(focus, equals: id)
            .padding(.horizontal, 14)
            .padding(.vertical, 10)
            .accessibilityIdentifier(id)
    }

    @ViewBuilder private var rename: some View {
        StreamHeading(text: "Rename")
        field("Name", "rename-field") { named() }
        done("rename-done", "Done") { named() }
    }

    private func named() {
        filters.edit { $0.rename($0.at, text) }
        page = .profiles
        land("profile-rename")
    }

    // MARK: From one Kumori to another

    @ViewBuilder private var copy: some View {
        let code = book.code
        StreamHeading(text: "Export")
        ProfileCode(text: code)
            .frame(width: 320, height: 320)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 12)
        Text("Scan this with your phone to copy \(book.profile.name) as text. Import takes it on another Kumori.")
            .font(TVType.caption)
            .foregroundStyle(.streamSoft)
            .fixedSize(horizontal: false, vertical: true)
            .padding(.horizontal, 24)
        Text(verbatim: code)
            .font(.system(size: 23, weight: .medium, design: .monospaced))
            .foregroundStyle(TVColor.primary)
            .fixedSize(horizontal: false, vertical: true)
            .padding(.horizontal, 24)
            .padding(.vertical, 12)
            .accessibilityIdentifier("overlay-code")
        done("copy-done", "Done") {
            page = .profiles
            land("profile-export")
        }
    }

    @ViewBuilder private var paste: some View {
        StreamHeading(text: "Import")
        Text(refused ? "That isn\u{2019}t a whole profile. Copy all of its text and try again."
             : "Paste a profile\u{2019}s text with the keyboard on your iPhone, or type it.")
            .font(TVType.caption)
            .foregroundStyle(refused ? StreamInk.felt : Color(white: 0.82))
            .fixedSize(horizontal: false, vertical: true)
            .padding(.horizontal, 24)
        field("Profile text", "paste-field") { take() }
        done("paste-done", "Import") { take() }
    }

    private func take() {
        guard !text.isEmpty else { return }
        open = nil
        guard filters.edit({ $0.add(code: text) }) != nil else {
            refused = true
            land("paste-field")
            return
        }
        page = .main
        land("overlay-profile")
    }
}

/// A profile's text as a QR code, dimmed a little: a white square in a dark room is a lamp.
private struct ProfileCode: View {
    let text: String
    @State private var image: UIImage?

    var body: some View {
        ZStack {
            RoundedRectangle(cornerRadius: 20, style: .continuous).fill(Color(white: 0.82))
            if let image {
                Image(uiImage: image)
                    .interpolation(.none)
                    .resizable()
                    .scaledToFit()
                    .blendMode(.multiply)
                    .padding(14)
            }
        }
        .compositingGroup()
        .task(id: text) { image = QRCode.image(text) }
        .accessibilityLabel("Code for this profile")
    }
}
