import SwiftUI
import UIKit

/// The two lights in the edge of the tab that is open, on the system's own glass tab bar. The
/// bar stays the system's, with its focus, its glass and the way it slides away; this only puts
/// the lights into it, over the open tab, so they go wherever the bar goes. They pass each other
/// when another tab opens. Under focus the tab is the system's white platter, which needs none.
/// If a later tvOS builds its bar another way, the tab isn't found and nothing is drawn.
struct TabBarLight: UIViewRepresentable {
    /// The open tab, and its place among them.
    let title: String
    let index: Int

    func makeUIView(context: Context) -> TabBarLightView { TabBarLightView() }
    func updateUIView(_ view: TabBarLightView, context: Context) { view.show(title, at: index) }
    static func dismantleUIView(_ view: TabBarLightView, coordinator: ()) { view.away() }
}

@MainActor
final class TabBarLightState: ObservableObject {
    @Published var lit = false
    @Published var place = 0
}

private struct TabBarLightFace: View {
    @ObservedObject var state: TabBarLightState

    var body: some View {
        TVGleam(lit: state.lit, radius: 100, place: state.place).tvAccessibilityBridge()
    }
}

final class TabBarLightView: UIView {
    private let state = TabBarLightState()
    private lazy var face = UIHostingController(rootView: TabBarLightFace(state: state))
    private var title = ""
    private var index: Int?
    private var watch: NSObjectProtocol?

    override init(frame: CGRect) {
        super.init(frame: frame)
        isUserInteractionEnabled = false
        isAccessibilityElement = false
        watch = NotificationCenter.default.addObserver(forName: UIFocusSystem.didUpdateNotification, object: nil, queue: .main) { [weak self] _ in
            // Once focus has finished moving, not in the middle of it.
            DispatchQueue.main.async { self?.place(animated: true) }
        }
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) is not used") }

    func show(_ title: String, at index: Int) {
        let was = self.index
        self.title = title
        self.index = index
        if let was, was != index { state.place += index > was ? 1 : -1 }
        // The bar lays the new tab out first.
        DispatchQueue.main.async { [weak self] in self?.place(animated: was != nil) }
    }

    func away() {
        if let watch { NotificationCenter.default.removeObserver(watch) }
        watch = nil
        face.view.removeFromSuperview()
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        DispatchQueue.main.async { [weak self] in self?.place(animated: false) }
    }

    private func place(animated: Bool) {
        guard let window, let bar = Self.find(UITabBar.self, in: window), let frame = tab(in: bar) else {
            if state.lit { state.lit = false }
            return
        }
        let view: UIView = face.view
        if view.superview !== bar {
            view.backgroundColor = .clear
            view.isUserInteractionEnabled = false
            view.accessibilityElementsHidden = true
            view.frame = frame
            bar.addSubview(view)
        } else if view.frame != frame {
            if animated, !UIAccessibility.isReduceMotionEnabled {
                UIView.animate(springDuration: 0.42, bounce: 0.1) { view.frame = frame }
            } else {
                view.frame = frame
            }
        }
        if bar.subviews.last !== view { bar.bringSubviewToFront(view) }
        // Focus on the bar shows as the white platter on this very tab. Asked of the views, not
        // by going up `parentFocusEnvironment`, which nothing says has an end while a page is
        // being dismissed.
        let focused = UIFocusSystem.focusSystem(for: window)?.focusedItem as? UIView
        let onBar = focused?.isDescendant(of: bar) ?? false
        if state.lit == onBar { state.lit = !onBar }
    }

    private static func find<V: UIView>(_ type: V.Type, in view: UIView) -> V? {
        if let hit = view as? V { return hit }
        for s in view.subviews { if let hit = find(type, in: s) { return hit } }
        return nil
    }

    /// Where the open tab's fill is, in the bar: the smallest view that holds its title with room
    /// to spare. The fill isn't around the title in the tree, only on screen. Without one, the
    /// room the system leaves round a title.
    private func tab(in bar: UITabBar) -> CGRect? {
        guard let label = Self.label(title, in: bar) else { return nil }
        let text = label.convert(label.bounds, to: bar)
        var best: CGRect?
        func walk(_ v: UIView) {
            if v === face.view || v.isHidden { return }
            let f = v.convert(v.bounds, to: bar)
            if f.insetBy(dx: 12, dy: 6).contains(text), f.width < text.width + 140, f.height < 90,
               f.width * f.height < best.map({ $0.width * $0.height }) ?? .infinity { best = f }
            v.subviews.forEach(walk)
        }
        bar.subviews.forEach(walk)
        return best ?? text.insetBy(dx: -34, dy: (text.height - 58) / 2)
    }

    private static func label(_ title: String, in view: UIView) -> UILabel? {
        if let l = view as? UILabel, l.text == title, !l.isHidden { return l }
        for s in view.subviews { if let hit = label(title, in: s) { return hit } }
        return nil
    }

    #if DEBUG
    /// How the bar is built, for a UI test to read.
    static func dump(_ window: UIWindow?) -> String {
        guard let window, let bar = find(UITabBar.self, in: window) else { return "no bar" }
        var out = bar.subviews.contains { String(describing: type(of: $0)).contains("TabBarLightFace") } ? "(lit)\n" : ""
        func walk(_ v: UIView, _ depth: Int) {
            let f = v.convert(v.bounds, to: window)
            out += String(repeating: " ", count: depth) + "\(type(of: v)) \(Int(f.minX)),\(Int(f.minY)),\(Int(f.width))x\(Int(f.height)) a\(v.alpha) \((v as? UILabel)?.text ?? "")\n"
            v.subviews.forEach { walk($0, depth + 1) }
        }
        walk(bar, 0)
        return out
    }
    #endif
}
