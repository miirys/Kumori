#include "input/InputThread.h"
#include "input/WindowInput.h"
#include "stream/Reports.h"

#include "cursor-shape-v1-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "pointer-warp-v1-client-protocol.h"
#include "presentation-time-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"
#include "tearing-control-v1-client-protocol.h"
#include "viewporter-client-protocol.h"

#include <QLoggingCategory>

#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>

#include <cstring>
#include <map>
#include <numeric>

namespace kumori {

Q_LOGGING_CATEGORY(lcWayland, "kumori.input.wayland")

namespace {

// Deletes a protocol object with the request it has for that.
template <auto Destroy>
struct Deleter {
    template <typename T>
    void operator()(T* object) const { Destroy(object); }
};
template <typename T, auto Destroy>
using Owned = std::unique_ptr<T, Deleter<Destroy>>;

constexpr auto kUnlockAnyway = std::chrono::milliseconds(60);

wp_cursor_shape_device_v1_shape systemShape(PointerShape shape)
{
    switch (shape) {
    case PointerShape::Text: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    case PointerShape::Wait: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_WAIT;
    case PointerShape::Cross: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR;
    case PointerShape::Progress: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_PROGRESS;
    case PointerShape::ResizeNwse: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE;
    case PointerShape::ResizeNesw: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE;
    case PointerShape::ResizeEw: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE;
    case PointerShape::ResizeNs: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE;
    case PointerShape::Move: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE;
    case PointerShape::Hand: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    case PointerShape::Help: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_HELP;
    case PointerShape::Hidden:
    case PointerShape::Arrow:
    case PointerShape::Unavailable: break;
    }
    return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
}

MouseButton buttonFrom(std::uint32_t code)
{
    switch (code) {
    case BTN_LEFT: return MouseButton::Left;
    case BTN_MIDDLE: return MouseButton::Middle;
    case BTN_RIGHT: return MouseButton::Right;
    case BTN_SIDE:
    case BTN_BACK: return MouseButton::Back;
    case BTN_EXTRA:
    case BTN_FORWARD: return MouseButton::Forward;
    default: return MouseButton(0);
    }
}

// Takes the descriptor over. Null when it holds no keymap.
xkb_keymap* readKeymap(xkb_context* context, std::uint32_t format, int fd, std::uint32_t size)
{
    xkb_keymap* keymap = nullptr;
    void* map = format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 ? mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    if (map != MAP_FAILED) {
        const auto* text = static_cast<const char*>(map);
        keymap = xkb_keymap_new_from_buffer(context, text, strnlen(text, size), XKB_KEYMAP_FORMAT_TEXT_V1,
                                            XKB_KEYMAP_COMPILE_NO_FLAGS);
        munmap(map, size);
    }
    close(fd);
    return keymap;
}

} // namespace

// Reads the mouse and keyboard from the compositor on a queue of its own, next to the toolkit's,
// over the toolkit's connection. The compositor moves the pointer; this only chooses its picture.
class WaylandBackend final : public WindowInput {
public:
    WaylandBackend(wl_display* display, InputCore::Events events, Hooks hooks);
    ~WaylandBackend() override;

    InputCore& core() override { return *m_core; }
    void setWindow(std::uintptr_t handle) override;
    void setContent(const QMargins& frame, const QSize& size, double devicePixelRatio) override;
    void toolkitTookPointer() override;
    void frameCommitted() override;

    void showShape(PointerShape shape) override;
    void showImage(const PointerImage& image, double devicePixelRatio) override;
    void hide() override;
    void release() override;
    void lock() override;
    void unlock(std::optional<QPointF> at) override;
    void grabKeyboard(bool on) override;
    void hurry(bool on) override;
    void post(std::function<void()> work) override;

private:
    struct Wayland;
    void run();

    Hooks m_hooks;
    std::unique_ptr<InputCore> m_core;
    std::unique_ptr<Wayland> m_wl;
    InputThread m_thread;
};

struct WaylandBackend::Wayland {
    WaylandBackend& owner;
    InputCore& core;
    wl_display* display;

    // Declared in the order they are needed, so they go away in the opposite one.
    Owned<wl_event_queue, wl_event_queue_destroy> queue;
    Owned<wl_registry, wl_registry_destroy> registry;
    Owned<wl_compositor, wl_compositor_destroy> compositor;
    Owned<wl_shm, wl_shm_destroy> shm;
    Owned<wp_viewporter, wp_viewporter_destroy> viewporter;
    Owned<wp_cursor_shape_manager_v1, wp_cursor_shape_manager_v1_destroy> shapes;
    Owned<zwp_relative_pointer_manager_v1, zwp_relative_pointer_manager_v1_destroy> relatives;
    Owned<zwp_pointer_constraints_v1, zwp_pointer_constraints_v1_destroy> constraints;
    Owned<zwp_keyboard_shortcuts_inhibit_manager_v1, zwp_keyboard_shortcuts_inhibit_manager_v1_destroy> inhibitors;
    Owned<wp_pointer_warp_v1, wp_pointer_warp_v1_destroy> warp;
    Owned<wp_tearing_control_manager_v1, wp_tearing_control_manager_v1_destroy> tearings;
    Owned<wp_presentation, wp_presentation_destroy> presentation;
    Owned<wl_seat, wl_seat_release> seat;
    std::uint32_t seatName = 0;
    Owned<wl_pointer, wl_pointer_release> pointer;
    Owned<wl_keyboard, wl_keyboard_release> keyboard;
    Owned<zwp_relative_pointer_v1, zwp_relative_pointer_v1_destroy> relative;
    Owned<wp_cursor_shape_device_v1, wp_cursor_shape_device_v1_destroy> shapeDevice;
    Owned<zwp_locked_pointer_v1, zwp_locked_pointer_v1_destroy> locked;
    Owned<zwp_keyboard_shortcuts_inhibitor_v1, zwp_keyboard_shortcuts_inhibitor_v1_destroy> inhibitor;
    Owned<wp_tearing_control_v1, wp_tearing_control_v1_destroy> tearing; // the window's; there may be only one
    Owned<struct wp_presentation_feedback, wp_presentation_feedback_destroy> asked; // about the next picture
    Owned<wl_cursor_theme, wl_cursor_theme_destroy> theme;
    int themeScale = 0;
    Owned<wl_surface, wl_surface_destroy> pointerSurface;
    Owned<wp_viewport, wp_viewport_destroy> pointerViewport;
    std::map<wl_buffer*, Owned<wl_buffer, wl_buffer_destroy>> buffers; // the compositor still reads these

    Owned<xkb_context, xkb_context_unref> xkb{xkb_context_new(XKB_CONTEXT_NO_FLAGS)};
    Owned<xkb_keymap, xkb_keymap_unref> keymap;
    Owned<xkb_state, xkb_state_unref> keys;

    wl_surface* surface = nullptr; // the toolkit's
    QMargins frame;
    QSize content;
    double ratio = 1;

    // How pictures get to the screen while playing, looked at once a second. For the log only.
    struct Screen {
        InputCore::Clock::time_point askedAt{}, sentAt{};
        int told = 0, straight = 0, waited = 0, gone = 0;
        double sum = 0, most = 0;
    } screen;
    void sent(InputCore::Clock::time_point at)
    {
        if (asked) {
            if (screen.sentAt == InputCore::Clock::time_point{}) screen.sentAt = at;
            return;
        }
        if (!presentation || !surface || at - screen.askedAt < std::chrono::seconds(1)) return;
        screen.askedAt = at;
        screen.sentAt = {};
        asked.reset(wp_presentation_feedback(presentation.get(), surface));
        static constexpr wp_presentation_feedback_listener listener{
            .sync_output = [](void*, struct wp_presentation_feedback*, wl_output*) {},
            .presented = [](void* self, struct wp_presentation_feedback*, std::uint32_t high, std::uint32_t low, std::uint32_t ns, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t flags) {
                auto& s = static_cast<Wayland*>(self)->screen;
                const InputCore::Clock::time_point lit{std::chrono::duration_cast<InputCore::Clock::duration>(std::chrono::seconds((std::uint64_t(high) << 32) | low) + std::chrono::nanoseconds(ns))};
                if (s.sentAt != InputCore::Clock::time_point{}) {
                    const double ms = std::chrono::duration<double, std::milli>(lit - s.sentAt).count();
                    s.sum += ms;
                    s.most = std::max(s.most, ms);
                    ++s.told;
                    s.straight += bool(flags & WP_PRESENTATION_FEEDBACK_KIND_ZERO_COPY);
                    s.waited += bool(flags & WP_PRESENTATION_FEEDBACK_KIND_VSYNC);
                }
                static_cast<Wayland*>(self)->answered();
            },
            .discarded = [](void* self, struct wp_presentation_feedback*) {
                ++static_cast<Wayland*>(self)->screen.gone;
                static_cast<Wayland*>(self)->answered();
            },
        };
        wp_presentation_feedback_add_listener(asked.get(), &listener, this);
        wl_display_flush(display);
    }
    void answered()
    {
        asked.reset();
        auto& s = screen;
        if (s.told + s.gone < 15) return;
        if (s.told) reports().start([s] {
            qCInfo(lcWayland).noquote() << QStringLiteral("to the screen: %1 ms, at most %2 | of %3 pictures %4 went straight there, %5 waited for its beat, %6 were passed over").arg(s.sum / s.told, 0, 'f', 1).arg(s.most, 0, 'f', 1).arg(s.told + s.gone).arg(s.straight).arg(s.waited).arg(s.gone);
        });
        s = {.askedAt = s.askedAt};
    }

    std::uint32_t enterSerial = 0;
    bool inside = false;      // the pointer is on our surface
    bool overContent = false; // and not on the frame around it
    bool wantLock = false;
    bool wantGrab = false;
    std::optional<InputCore::Clock::time_point> unlockBy;

    // What the pointer should look like, to be said again whenever it comes back.
    std::function<void()> look;

    struct Wheel {
        double smooth = 0;
        int notches = 0;
        int fine = 0;
        bool any = false;
    } wheel;

    Wayland(WaylandBackend& o, wl_display* d) : owner(o), core(*o.m_core), display(d)
    {
        queue.reset(wl_display_create_queue(display));
        auto* wrapped = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapped), queue.get());
        registry.reset(wl_display_get_registry(wrapped));
        wl_proxy_wrapper_destroy(wrapped);
        static constexpr wl_registry_listener listener{
            .global = [](void* self, wl_registry*, std::uint32_t name, const char* interface, std::uint32_t version) {
                static_cast<Wayland*>(self)->global(name, interface, version);
            },
            .global_remove = [](void* self, wl_registry*, std::uint32_t name) {
                auto& w = *static_cast<Wayland*>(self);
                if (name == w.seatName)
                    w.dropSeat();
            },
        };
        wl_registry_add_listener(registry.get(), &listener, this);
        wl_display_roundtrip_queue(display, queue.get());
        wl_display_roundtrip_queue(display, queue.get());
        if (!constraints || !relatives)
            qCWarning(lcWayland) << "the compositor cannot lock the pointer; mouse-look will not work";
    }

    template <auto Destroy, typename T>
    void bind(Owned<T, Destroy>& into, const wl_interface& interface, std::uint32_t name, std::uint32_t version)
    {
        into.reset(static_cast<T*>(wl_registry_bind(registry.get(), name, &interface, version)));
    }

    void global(std::uint32_t name, std::string_view interface, std::uint32_t version)
    {
        if (interface == wl_compositor_interface.name)
            bind(compositor, wl_compositor_interface, name, std::min(version, 4u));
        else if (interface == wl_shm_interface.name)
            bind(shm, wl_shm_interface, name, 1);
        else if (interface == wp_viewporter_interface.name)
            bind(viewporter, wp_viewporter_interface, name, 1);
        else if (interface == wp_cursor_shape_manager_v1_interface.name)
            bind(shapes, wp_cursor_shape_manager_v1_interface, name, 1);
        else if (interface == zwp_relative_pointer_manager_v1_interface.name)
            bind(relatives, zwp_relative_pointer_manager_v1_interface, name, 1);
        else if (interface == zwp_pointer_constraints_v1_interface.name)
            bind(constraints, zwp_pointer_constraints_v1_interface, name, 1);
        else if (interface == zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name)
            bind(inhibitors, zwp_keyboard_shortcuts_inhibit_manager_v1_interface, name, 1);
        else if (interface == wp_pointer_warp_v1_interface.name)
            bind(warp, wp_pointer_warp_v1_interface, name, 1);
        else if (interface == wp_presentation_interface.name)
            bind(presentation, wp_presentation_interface, name, 1);
        else if (interface == wp_tearing_control_manager_v1_interface.name)
            bind(tearings, wp_tearing_control_manager_v1_interface, name, 1);
        else if (interface == wl_seat_interface.name && !seat && version >= 5) {
            bind(seat, wl_seat_interface, name, std::min(version, 8u));
            seatName = name;
            static constexpr wl_seat_listener listener{
                .capabilities = [](void* self, wl_seat*, std::uint32_t caps) {
                    static_cast<Wayland*>(self)->capabilities(caps);
                },
                .name = [](void*, wl_seat*, const char*) {},
            };
            wl_seat_add_listener(seat.get(), &listener, this);
        }
    }

    void capabilities(std::uint32_t caps)
    {
        if (!(caps & WL_SEAT_CAPABILITY_POINTER))
            dropPointer();
        else if (!pointer)
            addPointer();
        if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD))
            dropKeyboard();
        else if (!keyboard)
            addKeyboard();
    }

    void dropSeat()
    {
        dropPointer();
        dropKeyboard();
        seat.reset();
        seatName = 0;
    }

    void dropPointer()
    {
        locked.reset();
        relative.reset();
        shapeDevice.reset();
        pointer.reset();
        inside = overContent = false;
    }

    void dropKeyboard()
    {
        if (keyboard)
            core.focusChanged(false);
        inhibitor.reset();
        keyboard.reset();
    }

    // ---------- Pointer ----------

    void addPointer()
    {
        pointer.reset(wl_seat_get_pointer(seat.get()));
        static constexpr wl_pointer_listener listener{
            .enter = [](void* self, wl_pointer*, std::uint32_t serial, wl_surface* on, wl_fixed_t x, wl_fixed_t y) {
                auto& w = *static_cast<Wayland*>(self);
                w.inside = on && on == w.surface;
                w.overContent = false;
                w.enterSerial = serial;
                if (w.inside)
                    w.pointerAt(x, y);
            },
            .leave = [](void* self, wl_pointer*, std::uint32_t, wl_surface*) {
                auto& w = *static_cast<Wayland*>(self);
                w.inside = w.overContent = false;
            },
            .motion = [](void* self, wl_pointer*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
                auto& w = *static_cast<Wayland*>(self);
                if (w.inside)
                    w.pointerAt(x, y);
            },
            .button = [](void* self, wl_pointer*, std::uint32_t, std::uint32_t, std::uint32_t code, std::uint32_t state) {
                auto& w = *static_cast<Wayland*>(self);
                const bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
                const auto which = buttonFrom(code);
                if (which != MouseButton(0) && (!down || w.overContent))
                    w.core.button(which, down);
            },
            .axis = [](void* self, wl_pointer*, std::uint32_t, std::uint32_t axis, wl_fixed_t value) {
                auto& w = *static_cast<Wayland*>(self);
                if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
                    w.wheel.smooth += wl_fixed_to_double(value);
                    w.wheel.any = true;
                }
            },
            .frame = [](void* self, wl_pointer*) { static_cast<Wayland*>(self)->turnWheel(); },
            .axis_source = [](void*, wl_pointer*, std::uint32_t) {},
            .axis_stop = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
            .axis_discrete = [](void* self, wl_pointer*, std::uint32_t axis, std::int32_t steps) {
                if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL)
                    static_cast<Wayland*>(self)->wheel.notches += steps;
            },
            .axis_value120 = [](void* self, wl_pointer*, std::uint32_t axis, std::int32_t value) {
                if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL)
                    static_cast<Wayland*>(self)->wheel.fine += value;
            },
            .axis_relative_direction = [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
#ifdef WL_POINTER_WARP_SINCE_VERSION // only in newer copies of the protocol
            .warp = [](void*, wl_pointer*, wl_fixed_t, wl_fixed_t) {},
#endif
        };
        wl_pointer_add_listener(pointer.get(), &listener, this);
        if (shapes)
            shapeDevice.reset(wp_cursor_shape_manager_v1_get_pointer(shapes.get(), pointer.get()));
        if (relatives) {
            relative.reset(zwp_relative_pointer_manager_v1_get_relative_pointer(relatives.get(), pointer.get()));
            static constexpr zwp_relative_pointer_v1_listener moved{
                // The last two are what the mouse itself counted, before the desktop's acceleration.
                .relative_motion = [](void* self, zwp_relative_pointer_v1*, std::uint32_t, std::uint32_t, wl_fixed_t,
                                      wl_fixed_t, wl_fixed_t dx, wl_fixed_t dy) {
                    auto& w = *static_cast<Wayland*>(self);
                    if (w.inside)
                        w.core.pointerBy(wl_fixed_to_double(dx), wl_fixed_to_double(dy));
                },
            };
            zwp_relative_pointer_v1_add_listener(relative.get(), &moved, this);
        }
        applyLock();
    }

    void pointerAt(wl_fixed_t x, wl_fixed_t y)
    {
        const QPointF at(wl_fixed_to_double(x) - frame.left(), wl_fixed_to_double(y) - frame.top());
        const bool over = QRectF(QPointF(0, 0), QSizeF(content)).contains(at);
        if (over != overContent) {
            overContent = over;
            if (over && look)
                look();
            else if (!over)
                handBack();
        }
        core.pointerAt(at);
    }

    // The toolkit says nothing to the compositor when it believes its arrow is up already, so the
    // arrow is put up from here before it takes over.
    void handBack()
    {
        if (inside)
            applyShape(PointerShape::Arrow);
        owner.m_hooks.toolkitPointer();
    }

    void turnWheel()
    {
        const Wheel turned = std::exchange(wheel, {});
        if (!turned.any && !turned.fine && !turned.notches)
            return;
        // Down is positive here and negative on Windows. A finger's scroll has no notches; 15 of
        // its units are worth one.
        const double delta = turned.fine      ? -turned.fine
                             : turned.notches ? -turned.notches * 120.0
                                              : -turned.smooth * 120.0 / 15.0;
        if (overContent)
            core.wheel(delta);
    }

    void applyLock()
    {
        if (!wantLock || locked || !surface || !pointer || !constraints)
            return;
        locked.reset(zwp_pointer_constraints_v1_lock_pointer(constraints.get(), surface, pointer.get(), nullptr,
                                                             ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT));
        static constexpr zwp_locked_pointer_v1_listener listener{
            .locked = [](void*, zwp_locked_pointer_v1*) { qCDebug(lcWayland) << "pointer locked"; },
            .unlocked = [](void*, zwp_locked_pointer_v1*) { qCDebug(lcWayland) << "pointer let go by the compositor"; },
        };
        zwp_locked_pointer_v1_add_listener(locked.get(), &listener, this);
    }

    void unlock(std::optional<QPointF> at)
    {
        wantLock = false;
        if (!locked)
            return;
        if (!at) {
            locked.reset();
            return;
        }
        const auto x = wl_fixed_from_double(at->x() + frame.left());
        const auto y = wl_fixed_from_double(at->y() + frame.top());
        if (warp) {
            locked.reset();
            if (inside)
                wp_pointer_warp_v1_warp_pointer(warp.get(), surface, pointer.get(), x, y, enterSerial);
            return;
        }
        // The hint counts from the window's next commit on, and that is the toolkit's to make.
        zwp_locked_pointer_v1_set_cursor_position_hint(locked.get(), x, y);
        unlockBy = InputCore::Clock::now() + kUnlockAnyway;
        owner.m_hooks.needsFrame();
    }

    void finishUnlock()
    {
        unlockBy.reset();
        if (!wantLock)
            locked.reset();
    }

    // ---------- The pointer's picture ----------

    void setLook(std::function<void()> next)
    {
        look = std::move(next);
        if (look && overContent)
            look();
    }

    void applyHidden() { wl_pointer_set_cursor(pointer.get(), enterSerial, nullptr, 0, 0); }

    void applyShape(PointerShape shape)
    {
        if (shapeDevice) {
            wp_cursor_shape_device_v1_set_shape(shapeDevice.get(), enterSerial, systemShape(shape));
            return;
        }
        const int scale = std::max(1, qCeil(ratio));
        if (!theme || themeScale != scale) {
            bool known = false;
            const int size = qEnvironmentVariableIntValue("XCURSOR_SIZE", &known);
            theme.reset(wl_cursor_theme_load(getenv("XCURSOR_THEME"), (known && size > 0 ? size : 24) * scale, shm.get()));
            themeScale = scale;
        }
        wl_cursor* cursor = nullptr;
        for (const auto look : {shape, PointerShape::Arrow}) {
            for (auto name = themeNames(look); theme && !cursor && *name; ++name)
                cursor = wl_cursor_theme_get_cursor(theme.get(), *name);
        }
        if (!cursor)
            return;
        const wl_cursor_image* image = cursor->images[0];
        makePointerSurface();
        if (pointerViewport)
            wp_viewport_set_destination(pointerViewport.get(), -1, -1);
        wl_surface_set_buffer_scale(pointerSurface.get(), scale);
        wl_surface_attach(pointerSurface.get(), wl_cursor_image_get_buffer(cursor->images[0]), 0, 0);
        wl_surface_damage_buffer(pointerSurface.get(), 0, 0, INT32_MAX, INT32_MAX);
        wl_surface_commit(pointerSurface.get());
        wl_pointer_set_cursor(pointer.get(), enterSerial, pointerSurface.get(), int(image->hotspot_x) / scale,
                              int(image->hotspot_y) / scale);
    }

    // Shows an image pixel for pixel. A surface has a whole number of interface pixels, and so does
    // the hotspot, but at 125 or 150 percent an image rarely does. It gets an empty border that
    // makes both come out even, instead of being resampled.
    void applyImage(const PointerImage& image, double devicePixelRatio)
    {
        int n = qRound(devicePixelRatio * 120), d = 120;
        const int common = std::gcd(n, d);
        n /= common;
        d /= common;
        if (!viewporter && d != 1)
            n = d = 1;
        const auto up = [n](int v) { return (v + n - 1) / n * n; };
        const QPoint hot(up(image.hotspot.x()), up(image.hotspot.y()));
        const QPoint shift = hot - image.hotspot;
        const QSize size(up(shift.x() + image.pixels.width()), up(shift.y() + image.pixels.height()));

        wl_buffer* buffer = makeBuffer(image.pixels, shift, size);
        if (!buffer)
            return;
        makePointerSurface();
        if (viewporter) {
            wl_surface_set_buffer_scale(pointerSurface.get(), 1);
            wp_viewport_set_destination(pointerViewport.get(), size.width() / n * d, size.height() / n * d);
        } else {
            wl_surface_set_buffer_scale(pointerSurface.get(), n);
        }
        wl_surface_attach(pointerSurface.get(), buffer, 0, 0);
        wl_surface_damage_buffer(pointerSurface.get(), 0, 0, INT32_MAX, INT32_MAX);
        wl_surface_commit(pointerSurface.get());
        wl_pointer_set_cursor(pointer.get(), enterSerial, pointerSurface.get(), hot.x() / n * d, hot.y() / n * d);
    }

    void makePointerSurface()
    {
        if (pointerSurface)
            return;
        pointerSurface.reset(wl_compositor_create_surface(compositor.get()));
        if (viewporter)
            pointerViewport.reset(wp_viewporter_get_viewport(viewporter.get(), pointerSurface.get()));
    }

    wl_buffer* makeBuffer(const QImage& pixels, QPoint at, QSize size)
    {
        const int stride = size.width() * 4;
        const std::size_t bytes = std::size_t(stride) * std::size_t(size.height());
        const int fd = memfd_create("kumori-pointer", MFD_CLOEXEC);
        if (fd < 0)
            return nullptr;
        void* memory = ftruncate(fd, off_t(bytes)) == 0
                           ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)
                           : MAP_FAILED;
        if (memory == MAP_FAILED) {
            close(fd);
            return nullptr;
        }
        auto* row = static_cast<std::uint8_t*>(memory) + at.y() * stride + at.x() * 4;
        for (int y = 0; y < pixels.height(); ++y, row += stride)
            std::memcpy(row, pixels.constScanLine(y), std::size_t(pixels.width()) * 4);
        munmap(memory, bytes);
        wl_shm_pool* pool = wl_shm_create_pool(shm.get(), fd, std::int32_t(bytes));
        wl_buffer* buffer = wl_shm_pool_create_buffer(pool, 0, size.width(), size.height(), stride, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
        close(fd);
        static constexpr wl_buffer_listener listener{
            .release = [](void* self, wl_buffer* done) { static_cast<Wayland*>(self)->buffers.erase(done); },
        };
        wl_buffer_add_listener(buffer, &listener, this);
        buffers[buffer].reset(buffer);
        return buffer;
    }

    // ---------- Keyboard ----------

    void addKeyboard()
    {
        keyboard.reset(wl_seat_get_keyboard(seat.get()));
        static constexpr wl_keyboard_listener listener{
            .keymap = [](void* self, wl_keyboard*, std::uint32_t format, std::int32_t fd, std::uint32_t size) {
                static_cast<Wayland*>(self)->setKeymap(format, fd, size);
            },
            .enter = [](void* self, wl_keyboard*, std::uint32_t, wl_surface* on, wl_array* held) {
                auto& w = *static_cast<Wayland*>(self);
                if (!on || on != w.surface)
                    return;
                w.core.focusChanged(true);
                // Ctrl or Shift may be down already. Anything else held was not meant for the game.
                const auto* codes = static_cast<const std::uint32_t*>(held->data);
                for (std::size_t i = 0; i < held->size / sizeof *codes; ++i) {
                    if (modifierOf(keyFromLinux(codes[i])))
                        w.core.key(codes[i], 0, true, 0);
                }
            },
            .leave = [](void* self, wl_keyboard*, std::uint32_t, wl_surface*) {
                static_cast<Wayland*>(self)->core.focusChanged(false);
            },
            .key = [](void* self, wl_keyboard*, std::uint32_t, std::uint32_t time, std::uint32_t code, std::uint32_t state) {
                auto& w = *static_cast<Wayland*>(self);
                w.core.key(code, w.latin(code), state != WL_KEYBOARD_KEY_STATE_RELEASED, time);
            },
            .modifiers = [](void* self, wl_keyboard*, std::uint32_t, std::uint32_t depressed, std::uint32_t latched,
                            std::uint32_t lockedMods, std::uint32_t group) {
                auto& w = *static_cast<Wayland*>(self);
                if (!w.keys)
                    return;
                xkb_state_update_mask(w.keys.get(), depressed, latched, lockedMods, 0, 0, group);
                const auto on = [&](const char* led) { return xkb_state_led_name_is_active(w.keys.get(), led) > 0; };
                w.core.locksChanged(std::uint8_t((on(XKB_LED_NAME_CAPS) ? LockCaps : 0) | (on(XKB_LED_NAME_NUM) ? LockNum : 0) |
                                                 (on(XKB_LED_NAME_SCROLL) ? LockScroll : 0)));
            },
            .repeat_info = [](void*, wl_keyboard*, std::int32_t, std::int32_t) {},
        };
        wl_keyboard_add_listener(keyboard.get(), &listener, this);
        applyGrab();
    }

    void setKeymap(std::uint32_t format, int fd, std::uint32_t size)
    {
        if (xkb_keymap* next = readKeymap(xkb.get(), format, fd, size)) {
            keymap.reset(next);
            keys.reset(xkb_state_new(next));
        }
    }

    char latin(std::uint32_t code) const
    {
        if (!keys)
            return 0;
        const xkb_keycode_t key = code + 8;
        const xkb_keysym_t* syms = nullptr;
        const int count = xkb_keymap_key_get_syms_by_level(keymap.get(), key, xkb_state_key_get_layout(keys.get(), key), 0, &syms);
        return count == 1 && syms[0] >= 'a' && syms[0] <= 'z' ? char(syms[0] - 'a' + 'A') : char(0);
    }

    void applyGrab()
    {
        if (!wantGrab)
            inhibitor.reset();
        else if (!inhibitor && inhibitors && surface && seat)
            inhibitor.reset(zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(inhibitors.get(), surface, seat.get()));
    }
};

WaylandBackend::WaylandBackend(wl_display* display, InputCore::Events events, Hooks hooks)
    : m_hooks(std::move(hooks)), m_core(std::make_unique<InputCore>(*this, std::move(events))),
      m_wl(std::make_unique<Wayland>(*this, display))
{
    m_thread.start([this] { run(); });
}

WaylandBackend::~WaylandBackend()
{
    m_thread.call([this] { m_core->setLink(nullptr); });
    m_thread.stop();
    auto* display = m_wl->display;
    m_wl.reset();
    wl_display_flush(display);
}

void WaylandBackend::run()
{
    auto* const display = m_wl->display;
    auto* const queue = m_wl->queue.get();
    while (!m_thread.stopping()) {
        while (wl_display_prepare_read_queue(display, queue) != 0)
            wl_display_dispatch_queue_pending(display, queue);
        auto wake = m_core->flush(InputCore::Clock::now());
        if (m_wl->unlockBy && (!wake || *m_wl->unlockBy < *wake))
            wake = m_wl->unlockBy;
        wl_display_flush(display);
        if (m_thread.wait(wl_display_get_fd(display), wake))
            wl_display_read_events(display);
        else
            wl_display_cancel_read(display);
        if (wl_display_dispatch_queue_pending(display, queue) < 0) {
            qCWarning(lcWayland) << "the compositor closed the connection";
            // The interface is on its way out too, and may still wait for posted work.
            while (!m_thread.stopping()) {
                m_thread.wait(-1, std::nullopt);
                m_thread.runPosted();
            }
            return;
        }
        if (m_wl->unlockBy && InputCore::Clock::now() >= *m_wl->unlockBy)
            m_wl->finishUnlock();
        m_thread.runPosted();
    }
}

void WaylandBackend::setWindow(std::uintptr_t handle)
{
    m_thread.call([this, surface = reinterpret_cast<wl_surface*>(handle)] {
        auto& w = *m_wl;
        if (w.surface == surface)
            return;
        w.unlockBy.reset();
        w.locked.reset();
        w.inhibitor.reset();
        w.tearing.reset();
        w.asked.reset();
        w.inside = w.overContent = false;
        m_core->focusChanged(false);
        w.surface = surface;
        if (surface) {
            // The compositor says who has the pointer and the keyboard only once, and that may be
            // over already. Asking for them anew makes it say so again. A seat with neither, such
            // as a couch PC with only a controller, must not be asked: that ends the connection.
            const bool hadPointer = static_cast<bool>(w.pointer);
            const bool hadKeyboard = static_cast<bool>(w.keyboard);
            w.dropPointer();
            w.dropKeyboard();
            if (hadPointer)
                w.addPointer();
            if (hadKeyboard)
                w.addKeyboard();
        }
        wl_display_flush(w.display);
    });
}

void WaylandBackend::setContent(const QMargins& frame, const QSize& size, double devicePixelRatio)
{
    post([this, frame, size, devicePixelRatio] {
        m_wl->frame = frame;
        m_wl->content = size;
        m_wl->ratio = devicePixelRatio;
    });
}

void WaylandBackend::toolkitTookPointer()
{
    post([this] {
        if (m_wl->look && m_wl->overContent)
            m_wl->look();
    });
}

void WaylandBackend::frameCommitted()
{
    post([this, at = InputCore::Clock::now()] {
        if (m_wl->unlockBy)
            m_wl->finishUnlock();
        if (m_wl->tearing)
            m_wl->sent(at);
    });
}

void WaylandBackend::showShape(PointerShape shape)
{
    m_wl->setLook([this, shape] { m_wl->applyShape(shape); });
}

void WaylandBackend::showImage(const PointerImage& image, double devicePixelRatio)
{
    m_wl->setLook([this, image, devicePixelRatio] { m_wl->applyImage(image, devicePixelRatio); });
}

void WaylandBackend::hide()
{
    m_wl->setLook([this] { m_wl->applyHidden(); });
}

void WaylandBackend::release()
{
    m_wl->look = {};
    m_wl->handBack();
}

void WaylandBackend::lock()
{
    m_wl->unlockBy.reset();
    m_wl->wantLock = true;
    m_wl->applyLock();
}

void WaylandBackend::unlock(std::optional<QPointF> at) { m_wl->unlock(at); }

void WaylandBackend::grabKeyboard(bool on)
{
    m_wl->wantGrab = on;
    m_wl->applyGrab();
}

// It counts from the window's next picture on. The compositor only heeds it in full screen.
void WaylandBackend::hurry(bool on)
{
    auto& w = *m_wl;
    if (!w.tearings || !w.surface || (!on && !w.tearing)) return;
    if (!w.tearing) w.tearing.reset(wp_tearing_control_manager_v1_get_tearing_control(w.tearings.get(), w.surface));
    wp_tearing_control_v1_set_presentation_hint(w.tearing.get(), on ? WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC : WP_TEARING_CONTROL_V1_PRESENTATION_HINT_VSYNC);
    wl_display_flush(w.display);
}

void WaylandBackend::post(std::function<void()> work) { m_thread.post(std::move(work)); }

std::unique_ptr<WindowInput> makeWaylandInput(void* display, InputCore::Events events, WindowInput::Hooks hooks)
{
    return std::make_unique<WaylandBackend>(static_cast<wl_display*>(display), std::move(events), std::move(hooks));
}

QString waylandLayoutName(void* toolkitDisplay)
{
    auto* const display = static_cast<wl_display*>(toolkitDisplay);
    const Owned<wl_event_queue, wl_event_queue_destroy> queue(wl_display_create_queue(display));
    struct Asked {
        Owned<wl_seat, wl_seat_release> seat;
        Owned<xkb_context, xkb_context_unref> xkb{xkb_context_new(XKB_CONTEXT_NO_FLAGS)};
        Owned<xkb_keymap, xkb_keymap_unref> keymap;
        std::uint32_t group = 0;
    } asked;
    auto* wrapped = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapped), queue.get());
    const Owned<wl_registry, wl_registry_destroy> registry(wl_display_get_registry(wrapped));
    wl_proxy_wrapper_destroy(wrapped);
    static constexpr wl_registry_listener globals{
        .global = [](void* self, wl_registry* from, std::uint32_t name, const char* interface, std::uint32_t version) {
            auto& a = *static_cast<Asked*>(self);
            if (std::string_view(interface) == wl_seat_interface.name && !a.seat && version >= 5)
                a.seat.reset(static_cast<wl_seat*>(wl_registry_bind(from, name, &wl_seat_interface, 5)));
        },
        .global_remove = [](void*, wl_registry*, std::uint32_t) {},
    };
    wl_registry_add_listener(registry.get(), &globals, &asked);
    wl_display_roundtrip_queue(display, queue.get());
    if (!asked.seat)
        return {};

    // Asking a seat without a keyboard for one ends the connection, so its answer comes first.
    std::uint32_t has = 0;
    static constexpr wl_seat_listener capabilities{
        .capabilities = [](void* into, wl_seat*, std::uint32_t caps) { *static_cast<std::uint32_t*>(into) = caps; },
        .name = [](void*, wl_seat*, const char*) {},
    };
    wl_seat_add_listener(asked.seat.get(), &capabilities, &has);
    wl_display_roundtrip_queue(display, queue.get());
    if (!(has & WL_SEAT_CAPABILITY_KEYBOARD))
        return {};

    // A new keyboard is told its keymap, and which of its layouts is on if a window here is in use.
    const Owned<wl_keyboard, wl_keyboard_release> keyboard(wl_seat_get_keyboard(asked.seat.get()));
    static constexpr wl_keyboard_listener listener{
        .keymap = [](void* self, wl_keyboard*, std::uint32_t format, std::int32_t fd, std::uint32_t size) {
            auto& a = *static_cast<Asked*>(self);
            a.keymap.reset(readKeymap(a.xkb.get(), format, fd, size));
        },
        .enter = [](void*, wl_keyboard*, std::uint32_t, wl_surface*, wl_array*) {},
        .leave = [](void*, wl_keyboard*, std::uint32_t, wl_surface*) {},
        .key = [](void*, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {},
        .modifiers = [](void* self, wl_keyboard*, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                        std::uint32_t group) { static_cast<Asked*>(self)->group = group; },
        .repeat_info = [](void*, wl_keyboard*, std::int32_t, std::int32_t) {},
    };
    wl_keyboard_add_listener(keyboard.get(), &listener, &asked);
    wl_display_roundtrip_queue(display, queue.get());
    return asked.keymap ? QString::fromUtf8(xkb_keymap_layout_get_name(asked.keymap.get(), asked.group)) : QString();
}

} // namespace kumori
