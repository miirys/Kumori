#include "ui/HdrWindow.h"

#include <QQuickWindow>

#ifdef Q_OS_LINUX
#include "color-management-v1-client-protocol.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QPlatformSurfaceEvent>

#include <cstring>
#include <mutex>
#include <set>

#include <unistd.h>
#endif

namespace kumori {

#ifdef Q_OS_LINUX

Q_LOGGING_CATEGORY(hdrLog, "kumori.hdr")

// Everything here lives on the toolkit's own queue, so its events come on the interface's thread.
// Qt leaves the window's colours alone unless it is asked for a colour space, which Kumori never does.
struct HdrWindow::Wayland {
    HdrWindow& owner;
    wl_display* display;
    wl_registry* registry = nullptr;
    wp_color_manager_v1* manager = nullptr;
    std::set<std::uint32_t> features, intents, curves, primaries;

    wp_image_description_v1* hdr = nullptr;
    wp_image_description_v1* preferred = nullptr;
    wp_color_management_surface_feedback_v1* feedback = nullptr;
    // What the display makes of the window, as it is being told.
    std::uint32_t reference = 0, brightest = 0;
    bool narrow = false;

    std::mutex lock; // the rest, which the render thread uses too
    wl_surface* surface = nullptr;
    wp_color_management_surface_v1* colour = nullptr;
    bool marked = false;

    Wayland(HdrWindow& o, wl_display* d) : owner(o), display(d)
    {
        static const wl_registry_listener listener{
            [](void* data, wl_registry* r, std::uint32_t name, const char* interface, std::uint32_t) {
                auto& w = *static_cast<Wayland*>(data);
                if (w.manager || std::strcmp(interface, wp_color_manager_v1_interface.name)) return;
                w.manager = static_cast<wp_color_manager_v1*>(wl_registry_bind(r, name, &wp_color_manager_v1_interface, 1));
                w.listen();
            },
            [](void*, wl_registry*, std::uint32_t) {}};
        registry = wl_display_get_registry(display);
        wl_registry_add_listener(registry, &listener, this);
        wl_display_flush(display);
    }

    ~Wayland()
    {
        setSurface(nullptr);
        if (hdr) wp_image_description_v1_destroy(hdr);
        if (manager) wp_color_manager_v1_destroy(manager);
        wl_registry_destroy(registry);
        wl_display_flush(display);
    }

    void listen()
    {
        static const wp_color_manager_v1_listener listener{
            [](void* data, wp_color_manager_v1*, std::uint32_t v) { static_cast<Wayland*>(data)->intents.insert(v); },
            [](void* data, wp_color_manager_v1*, std::uint32_t v) { static_cast<Wayland*>(data)->features.insert(v); },
            [](void* data, wp_color_manager_v1*, std::uint32_t v) { static_cast<Wayland*>(data)->curves.insert(v); },
            [](void* data, wp_color_manager_v1*, std::uint32_t v) { static_cast<Wayland*>(data)->primaries.insert(v); },
            [](void* data, wp_color_manager_v1*) { static_cast<Wayland*>(data)->known(); }};
        wp_color_manager_v1_add_listener(manager, &listener, this);
    }

    void known()
    {
        const bool can = features.contains(WP_COLOR_MANAGER_V1_FEATURE_PARAMETRIC) && curves.contains(WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ) && primaries.contains(WP_COLOR_MANAGER_V1_PRIMARIES_BT2020);
        qCInfo(hdrLog) << "HDR windows:" << (can ? "yes" : "no");
        if (!can) return;
        auto* made = wp_color_manager_v1_create_parametric_creator(manager);
        wp_image_description_creator_params_v1_set_primaries_named(made, WP_COLOR_MANAGER_V1_PRIMARIES_BT2020);
        wp_image_description_creator_params_v1_set_tf_named(made, WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ);
        hdr = wp_image_description_creator_params_v1_create(made);
        static const wp_image_description_v1_listener listener{
            [](void*, wp_image_description_v1*, std::uint32_t cause, const char* why) { qCWarning(hdrLog) << "HDR10 was refused:" << cause << why; },
            [](void* data, wp_image_description_v1*, std::uint32_t) {
                auto& o = static_cast<Wayland*>(data)->owner;
                o.m_ready = true;
                o.set(true, o.m_lit);
            }};
        wp_image_description_v1_add_listener(hdr, &listener, this);
        watch();
        wl_display_flush(display);
    }

    void setSurface(wl_surface* s)
    {
        {
            std::scoped_lock hold(lock);
            if (s == surface) return;
            surface = s;
            if (colour) wp_color_management_surface_v1_destroy(std::exchange(colour, nullptr));
            marked = false;
        }
        if (preferred) wp_image_description_v1_destroy(std::exchange(preferred, nullptr));
        if (feedback) wp_color_management_surface_feedback_v1_destroy(std::exchange(feedback, nullptr));
        if (hdr) watch();
    }

    // Asks what the display is like now, and again whenever that changes.
    void watch()
    {
        if (!surface || feedback) return;
        static const wp_color_management_surface_feedback_v1_listener listener{[](void* data, wp_color_management_surface_feedback_v1*, std::uint32_t) { static_cast<Wayland*>(data)->ask(); }};
        feedback = wp_color_manager_v1_get_surface_feedback(manager, surface);
        wp_color_management_surface_feedback_v1_add_listener(feedback, &listener, this);
        ask();
    }

    void ask()
    {
        if (preferred) wp_image_description_v1_destroy(preferred);
        preferred = wp_color_management_surface_feedback_v1_get_preferred_parametric(feedback);
        static const wp_image_description_v1_listener listener{
            [](void*, wp_image_description_v1*, std::uint32_t, const char*) {},
            [](void* data, wp_image_description_v1* d, std::uint32_t) { static_cast<Wayland*>(data)->read(d); }};
        wp_image_description_v1_add_listener(preferred, &listener, this);
        wl_display_flush(display);
    }

    void read(wp_image_description_v1* description)
    {
        reference = brightest = 0;
        narrow = false;
        static const wp_image_description_info_v1_listener listener = [] {
            using Info = wp_image_description_info_v1;
            wp_image_description_info_v1_listener l{};
            // This one goes away by itself.
            l.done = [](void* data, Info* info) {
                wp_image_description_info_v1_destroy(info);
                static_cast<Wayland*>(data)->told();
            };
            l.icc_file = [](void*, Info*, std::int32_t fd, std::uint32_t) { close(fd); };
            l.primaries = [](void*, Info*, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t) {};
            l.primaries_named = [](void* data, Info*, std::uint32_t name) { static_cast<Wayland*>(data)->narrow = name == WP_COLOR_MANAGER_V1_PRIMARIES_SRGB; };
            l.tf_power = [](void*, Info*, std::uint32_t) {};
            l.tf_named = [](void*, Info*, std::uint32_t) {};
            l.luminances = [](void* data, Info*, std::uint32_t, std::uint32_t, std::uint32_t white) { static_cast<Wayland*>(data)->reference = white; };
            l.target_primaries = l.primaries;
            l.target_luminance = [](void* data, Info*, std::uint32_t, std::uint32_t most) { static_cast<Wayland*>(data)->brightest = most; };
            l.target_max_cll = [](void*, Info*, std::uint32_t) {};
            l.target_max_fall = [](void*, Info*, std::uint32_t) {};
            return l;
        }();
        wp_image_description_info_v1_add_listener(wp_image_description_v1_get_information(description), &listener, this);
        wl_display_flush(display);
    }

    // KWin gives an ordinary display 200 nits, and white less than that when it is turned down.
    void told()
    {
        const bool lit = brightest > 250 && brightest > reference && !narrow;
        if (lit != owner.m_lit) qCInfo(hdrLog) << "the display shows HDR:" << (lit ? "yes" : "no");
        owner.set(owner.m_offered, lit);
    }

    // Goes out with the frame that is about to be handed over.
    void mark(bool on)
    {
        std::scoped_lock hold(lock);
        if (on == marked || !surface || !hdr) return;
        if (!colour) colour = wp_color_manager_v1_get_surface(manager, surface);
        // Relative: white stays as bright as other windows have it, and only what the display cannot
        // reach is cut off. The other way everything is dimmed to make room for the brightest.
        const auto intent = intents.contains(WP_COLOR_MANAGER_V1_RENDER_INTENT_RELATIVE) ? WP_COLOR_MANAGER_V1_RENDER_INTENT_RELATIVE : WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL;
        if (on) wp_color_management_surface_v1_set_image_description(colour, hdr, intent);
        else wp_color_management_surface_v1_unset_image_description(colour);
        marked = on;
        qCInfo(hdrLog) << "the window is in HDR:" << (on ? "yes" : "no") << "with" << owner.m_window->format().redBufferSize() << "bits";
    }
};

#else
struct HdrWindow::Wayland {};
#endif

HdrWindow::HdrWindow(QQuickWindow* window) : QObject(window), m_window(window)
{
    // Ahead of the picture, which is connected later and says so if it is in HDR.
    connect(window, &QQuickWindow::beforeRendering, this, [this] { m_wanted = false; }, Qt::DirectConnection);
#ifdef Q_OS_LINUX
    if (auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) {
        m_wl = std::make_unique<Wayland>(*this, wayland->display());
        connect(window, &QQuickWindow::afterRendering, this, [this] { m_wl->mark(m_wanted); }, Qt::DirectConnection);
        window->installEventFilter(this);
        if (window->handle()) m_wl->setSurface(reinterpret_cast<wl_surface*>(window->winId()));
    }
#endif
}

HdrWindow::~HdrWindow() = default;

HdrWindow* HdrWindow::of(const QQuickWindow* window) { return window ? window->findChild<HdrWindow*>(Qt::FindDirectChildrenOnly) : nullptr; }

void HdrWindow::set(bool offered, bool lit)
{
    if (offered == m_offered && lit == m_lit) return;
    m_offered = offered;
    m_lit = lit;
    emit changed();
}

bool HdrWindow::eventFilter(QObject* watched, QEvent* event)
{
#ifdef Q_OS_LINUX
    if (event->type() == QEvent::PlatformSurface) {
        const bool goes = static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed;
        m_wl->setSurface(goes ? nullptr : reinterpret_cast<wl_surface*>(m_window->winId()));
    }
#endif
    return QObject::eventFilter(watched, event);
}

} // namespace kumori
