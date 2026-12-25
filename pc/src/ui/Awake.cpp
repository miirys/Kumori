#include "ui/Awake.h"

#include <QGuiApplication>
#include <QQuickWindow>

#ifdef Q_OS_LINUX
#include "idle-inhibit-unstable-v1-client-protocol.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <X11/Xlib.h>

#include <cstring>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#include <timeapi.h>
#endif

namespace kumori {

using namespace Qt::StringLiterals;

#ifdef Q_OS_LINUX

// Desktops listen in different places: most on D-Bus, small Wayland compositors through a protocol
// of their own, and a bare X server only to its own timer. Each is told, and those that are not
// there don't answer.
struct Awake::Native {
    uint cookie = 0;
    bool asking = false;
    QTimer nudge;
    wl_registry* registry = nullptr;
    zwp_idle_inhibit_manager_v1* manager = nullptr;
    zwp_idle_inhibitor_v1* inhibitor = nullptr;

    ~Native()
    {
        if (inhibitor) zwp_idle_inhibitor_v1_destroy(inhibitor);
        if (manager) zwp_idle_inhibit_manager_v1_destroy(manager);
        if (registry) wl_registry_destroy(registry);
    }
};

static QDBusMessage saver(const QString& method)
{
    return QDBusMessage::createMethodCall(u"org.freedesktop.ScreenSaver"_s, u"/org/freedesktop/ScreenSaver"_s, u"org.freedesktop.ScreenSaver"_s, method);
}

void Awake::asked(bool on)
{
    auto bus = QDBusConnection::sessionBus();
    if (on && !m_native->cookie && !m_native->asking && bus.isConnected()) {
        m_native->asking = true;
        auto call = saver(u"Inhibit"_s);
        call << u"Kumori"_s << u"Playing a game"_s;
        auto* wait = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
        connect(wait, &QDBusPendingCallWatcher::finished, this, [this, wait] {
            wait->deleteLater();
            m_native->asking = false;
            if (const QDBusPendingReply<uint> r = *wait; r.isValid()) m_native->cookie = r.value();
            if (!m_on) asked(false); // it ended before the answer came
        });
    } else if (!on && m_native->cookie) {
        auto call = saver(u"UnInhibit"_s);
        call << std::exchange(m_native->cookie, 0u);
        bus.send(call);
    }

    if (const auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) {
        if (!on) {
            if (m_native->inhibitor) zwp_idle_inhibitor_v1_destroy(std::exchange(m_native->inhibitor, nullptr));
            return;
        }
        if (!m_native->registry) {
            static constexpr wl_registry_listener listener{
                .global = [](void* self, wl_registry* from, std::uint32_t name, const char* what, std::uint32_t) {
                    auto* n = static_cast<Native*>(self);
                    if (!std::strcmp(what, zwp_idle_inhibit_manager_v1_interface.name))
                        n->manager = static_cast<zwp_idle_inhibit_manager_v1*>(wl_registry_bind(from, name, &zwp_idle_inhibit_manager_v1_interface, 1));
                },
                .global_remove = [](void*, wl_registry*, std::uint32_t) {},
            };
            m_native->registry = wl_display_get_registry(wayland->display());
            wl_registry_add_listener(m_native->registry, &listener, m_native.get());
            wl_display_roundtrip(wayland->display());
        }
        if (m_native->manager && !m_native->inhibitor && m_window && m_window->isVisible())
            m_native->inhibitor = zwp_idle_inhibit_manager_v1_create_inhibitor(m_native->manager, reinterpret_cast<wl_surface*>(m_window->winId()));
    } else if (const auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
        m_native->nudge.stop();
        m_native->nudge.disconnect();
        if (!on) return;
        m_native->nudge.callOnTimeout(this, [d = x11->display()] { XResetScreenSaver(d); XFlush(d); });
        m_native->nudge.start(30000);
    }
}

#else

struct Awake::Native {};

void Awake::asked(bool on)
{
#ifdef Q_OS_WIN
    SetThreadExecutionState(on ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
    // Sleeps are cut into slices of 15 ms unless someone asks for better, and a controller is read
    // every millisecond while a game has it. Windows 11 stops listening to that, and saves power on
    // the program as a whole, when it thinks nobody is watching; a stream always counts.
    if (on) timeBeginPeriod(1);
    else timeEndPeriod(1);
    PROCESS_POWER_THROTTLING_STATE power{};
    power.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    power.ControlMask = on ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION : 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &power, sizeof power);
#endif
}

#endif

Awake::Awake() : m_native(std::make_unique<Native>()) {}
Awake::~Awake() = default;

void Awake::keep(QQuickWindow* window, bool on)
{
    if (on == m_on) return;
    m_window = window;
    m_on = on;
    asked(on);
}

} // namespace kumori
