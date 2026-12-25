#include "input/InputThread.h"
#include "input/WindowInput.h"

#include <QLoggingCategory>

#include <X11/XKBlib.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <map>
#include <utility>

namespace kumori {

Q_LOGGING_CATEGORY(lcX11, "kumori.input.x11")

namespace {

constexpr long kWindowEvents = KeyPressMask | KeyReleaseMask | FocusChangeMask | EnterWindowMask | LeaveWindowMask;
constexpr auto kHoldInterval = std::chrono::milliseconds(8);

struct CloseDisplay {
    void operator()(Display* d) const { XCloseDisplay(d); }
};

// A window can go away between two requests. Xlib's own answer to that is to end the program.
XErrorHandler g_toolkitErrors = nullptr;
std::atomic<Display*> g_ours{nullptr};

int onXError(Display* display, XErrorEvent* error)
{
    if (display != g_ours.load())
        return g_toolkitErrors ? g_toolkitErrors(display, error) : 0;
    qCDebug(lcX11) << "X error" << error->error_code << "for request" << error->request_code;
    return 0;
}

MouseButton buttonFrom(int number)
{
    switch (number) {
    case 1: return MouseButton::Left;
    case 2: return MouseButton::Middle;
    case 3: return MouseButton::Right;
    case 8: return MouseButton::Back;
    case 9: return MouseButton::Forward;
    default: return MouseButton(0);
    }
}

// What one mouse reports on its axes.
struct Mouse {
    // For a tablet or a virtual machine's pointer, which report a place: screen pixels per unit.
    std::array<double, 2> perUnit{};
    std::array<std::optional<double>, 2> last;
    int wheelAxis = -1;
    double wheelNotch = 0;
};

} // namespace

// Reads the mouse as it moves, through XInput's raw events, on a connection of its own. The X
// server moves the pointer; this only chooses its picture.
class X11Input final : public WindowInput {
public:
    X11Input(Display* display, int xinput, InputCore::Events events, Hooks hooks);
    ~X11Input() override;

    InputCore& core() override { return m_core; }
    void setWindow(std::uintptr_t handle) override;
    void setContent(const QMargins& frame, const QSize& size, double devicePixelRatio) override;
    void toolkitTookPointer() override;

    void showShape(PointerShape shape) override;
    void showImage(const PointerImage& image, double devicePixelRatio) override;
    void hide() override;
    void release() override;
    void lock() override;
    void unlock(std::optional<QPointF> at) override;
    void grabKeyboard(bool on) override;
    void post(std::function<void()> work) override { m_thread.post(std::move(work)); }

private:
    void run();
    void handle(XEvent& event);
    void handleRaw(const XIRawEvent& raw);
    void handleKey(XKeyEvent& key);
    void focusIn();
    void moved(const XIRawEvent& raw);
    void settle();
    void hold();
    Mouse& mouse(int id);
    void readButtonMap();
    void setCursor(Cursor cursor);
    Display* x() const { return m_display.get(); }

    Hooks m_hooks;
    InputCore m_core;
    std::unique_ptr<Display, CloseDisplay> m_display;
    int m_xinput;
    int m_xkb = -1;

    Window m_window = 0;
    QSize m_size;
    double m_ratio = 1;
    bool m_inside = false;
    bool m_stale = false; // the pointer moved since it was last asked for

    bool m_locked = false;
    std::optional<QPoint> m_place; // where the pointer was last seen before it was locked
    bool m_pointerGrabbed = false;
    bool m_keyboardGrabbed = false;
    InputCore::Clock::time_point m_heldAt{};

    std::map<int, Mouse> m_mice;
    std::array<unsigned char, 32> m_buttonMap{};
    std::bitset<256> m_down;

    Cursor m_empty = 0;
    Cursor m_cursor = 0; // ours to show, or 0 while the toolkit's is up

    InputThread m_thread;
};

X11Input::X11Input(Display* display, int xinput, InputCore::Events events, Hooks hooks)
    : m_hooks(std::move(hooks)), m_core(*this, std::move(events)), m_display(display), m_xinput(xinput)
{
    g_ours = display;
    g_toolkitErrors = XSetErrorHandler(onXError);

    static constexpr char nothing = 0;
    XColor black{};
    const Pixmap blank = XCreateBitmapFromData(x(), DefaultRootWindow(x()), &nothing, 1, 1);
    m_empty = XCreatePixmapCursor(x(), blank, blank, &black, &black, 0, 0);
    XFreePixmap(x(), blank);

    int major = XkbMajorVersion, minor = XkbMinorVersion;
    if (XkbQueryExtension(x(), nullptr, &m_xkb, nullptr, &major, &minor)) {
        XkbSetDetectableAutoRepeat(x(), True, nullptr);
        XkbSelectEvents(x(), XkbUseCoreKbd, XkbIndicatorStateNotifyMask, XkbIndicatorStateNotifyMask);
    }

    unsigned char bits[XIMaskLen(XI_LASTEVENT)] = {};
    for (const int event : {XI_RawMotion, XI_RawButtonPress, XI_RawButtonRelease})
        XISetMask(bits, event);
    unsigned char changes[XIMaskLen(XI_LASTEVENT)] = {};
    XISetMask(changes, XI_HierarchyChanged);
    XIEventMask masks[] = {{XIAllMasterDevices, sizeof bits, bits}, {XIAllDevices, sizeof changes, changes}};
    XISelectEvents(x(), DefaultRootWindow(x()), masks, 2);
    readButtonMap();
    m_thread.start([this] { run(); });
}

X11Input::~X11Input()
{
    setWindow(0);
    m_thread.stop();
    XSync(x(), False);
    XSetErrorHandler(g_toolkitErrors);
    g_ours = nullptr;
}

void X11Input::run()
{
    while (!m_thread.stopping()) {
        while (XPending(x()) > 0) {
            XEvent event;
            XNextEvent(x(), &event);
            handle(event);
        }
        settle();
        const auto wake = m_core.flush(InputCore::Clock::now());
        // Asking for the pointer may have brought more events in with the answer.
        if (XPending(x()) > 0)
            continue;
        m_thread.wait(ConnectionNumber(x()), wake);
        m_thread.runPosted();
    }
}

void X11Input::handle(XEvent& event)
{
    switch (event.type) {
    case GenericEvent:
        if (event.xcookie.extension == m_xinput && XGetEventData(x(), &event.xcookie)) {
            if (event.xcookie.evtype == XI_HierarchyChanged)
                m_mice.clear();
            else
                handleRaw(*static_cast<const XIRawEvent*>(event.xcookie.data));
            XFreeEventData(x(), &event.xcookie);
        }
        break;
    case KeyPress:
    case KeyRelease: handleKey(event.xkey); break;
    case FocusIn:
    case FocusOut:
        // The pointer resting on a window is not the window being used.
        if (event.xfocus.detail == NotifyPointer || event.xfocus.detail == NotifyInferior)
            break;
        if (event.type == FocusIn)
            focusIn();
        else
            m_core.focusChanged(false);
        break;
    case EnterNotify:
    case LeaveNotify:
        // Taking the pointer for mouse-look reports it as leaving, too.
        if (event.xcrossing.detail == NotifyInferior || m_pointerGrabbed)
            break;
        m_inside = event.type == EnterNotify;
        m_stale |= m_inside;
        break;
    case MappingNotify:
        XRefreshKeyboardMapping(&event.xmapping);
        if (event.xmapping.request == MappingPointer)
            readButtonMap();
        break;
    default:
        if (event.type == m_xkb) {
            const auto& xkb = reinterpret_cast<const XkbEvent&>(event);
            if (xkb.any.xkb_type == XkbIndicatorStateNotify)
                m_core.locksChanged(std::uint8_t(xkb.indicators.state & (LockCaps | LockNum | LockScroll)));
        }
    }
}

// ---------- Pointer ----------

void X11Input::handleRaw(const XIRawEvent& raw)
{
    if (raw.evtype == XI_RawMotion) {
        moved(raw);
        return;
    }
    const bool down = raw.evtype == XI_RawButtonPress;
    const int number = raw.detail >= 1 && raw.detail <= int(m_buttonMap.size()) ? m_buttonMap[raw.detail - 1] : raw.detail;
    if (number == 4 || number == 5) {
        // Fine wheels report themselves on an axis, and the server adds these presses for programs
        // that do not know about it.
        if (down && m_inside && !(raw.flags & XIPointerEmulated))
            m_core.wheel(number == 4 ? 120 : -120);
        return;
    }
    const auto which = buttonFrom(number);
    if (which == MouseButton(0) || (down && !m_inside))
        return;
    settle();
    m_core.button(which, down);
}

void X11Input::moved(const XIRawEvent& raw)
{
    Mouse& from = mouse(raw.sourceid);
    double by[2] = {};
    double wheel = 0;
    const double* value = raw.raw_values; // before the desktop's acceleration
    for (int axis = 0; axis < raw.valuators.mask_len * 8; ++axis) {
        if (!XIMaskIsSet(raw.valuators.mask, axis))
            continue;
        const double v = *value++;
        if (axis == from.wheelAxis)
            wheel = v;
        else if (axis < 2 && from.perUnit[axis] > 0)
            by[axis] = (v - std::exchange(from.last[axis], v).value_or(v)) * from.perUnit[axis];
        else if (axis < 2)
            by[axis] = v;
    }
    if (wheel != 0 && m_inside)
        m_core.wheel(-wheel / from.wheelNotch * 120);
    if (by[0] == 0 && by[1] == 0)
        return;
    m_stale = true;
    if (m_locked)
        m_core.pointerBy(by[0], by[1]);
}

// Asks where the pointer is, once for however much movement came in.
void X11Input::settle()
{
    if (m_locked) {
        hold();
        return;
    }
    if (!std::exchange(m_stale, false) || !m_window)
        return;
    Window root, child;
    int rootX, rootY, atX, atY;
    unsigned buttons;
    if (XQueryPointer(x(), m_window, &root, &child, &rootX, &rootY, &atX, &atY, &buttons)) {
        m_place = QPoint(atX, atY);
        m_core.pointerAt(QPointF(*m_place) / m_ratio);
    }
}

// Keeps the hidden pointer in the middle of the window. It must not reach another window, where a
// click would land, and an X server inside a Wayland desktop takes this as the request to lock it.
void X11Input::hold()
{
    if (!m_window || !m_stale)
        return;
    const auto now = InputCore::Clock::now();
    if (now - m_heldAt < kHoldInterval)
        return;
    m_heldAt = now;
    m_stale = false;
    if (!m_pointerGrabbed) // not possible while the toolkit still has a button's press
        m_pointerGrabbed = XGrabPointer(x(), m_window, False, ButtonPressMask | ButtonReleaseMask, GrabModeAsync,
                                        GrabModeAsync, m_window, m_empty, CurrentTime) == GrabSuccess;
    XWarpPointer(x(), 0, m_window, 0, 0, 0, 0, int(m_size.width() * m_ratio / 2), int(m_size.height() * m_ratio / 2));
}

void X11Input::lock()
{
    m_locked = m_stale = true;
    m_heldAt = {};
    hold();
}

void X11Input::unlock(std::optional<QPointF> at)
{
    m_locked = false;
    if (at)
        m_place = (*at * m_ratio).toPoint();
    if (m_window && m_place) {
        XWarpPointer(x(), 0, m_window, 0, 0, 0, 0, m_place->x(), m_place->y());
        m_stale = true;
    }
    if (std::exchange(m_pointerGrabbed, false))
        XUngrabPointer(x(), CurrentTime);
}

Mouse& X11Input::mouse(int id)
{
    const auto [at, isNew] = m_mice.try_emplace(id);
    Mouse& found = at->second;
    if (!isNew)
        return found;
    int count = 0;
    XIDeviceInfo* info = XIQueryDevice(x(), id, &count);
    for (int c = 0; info && c < info->num_classes; ++c) {
        if (info->classes[c]->type == XIValuatorClass) {
            const auto& axis = *reinterpret_cast<const XIValuatorClassInfo*>(info->classes[c]);
            if (axis.mode == XIModeAbsolute && axis.number < 2 && axis.max > axis.min) {
                const int screen = DefaultScreen(x());
                const int pixels = axis.number == 0 ? DisplayWidth(x(), screen) : DisplayHeight(x(), screen);
                found.perUnit[axis.number] = pixels / (axis.max - axis.min);
            }
        } else if (info->classes[c]->type == XIScrollClass) {
            const auto& scroll = *reinterpret_cast<const XIScrollClassInfo*>(info->classes[c]);
            if (scroll.scroll_type == XIScrollTypeVertical && scroll.increment != 0) {
                found.wheelAxis = scroll.number;
                found.wheelNotch = scroll.increment;
            }
        }
    }
    if (info)
        XIFreeDeviceInfo(info);
    return found;
}

void X11Input::readButtonMap()
{
    for (std::size_t i = 0; i < m_buttonMap.size(); ++i)
        m_buttonMap[i] = (unsigned char)(i + 1);
    XGetPointerMapping(x(), m_buttonMap.data(), int(m_buttonMap.size()));
}

// ---------- The pointer's picture ----------

void X11Input::setCursor(Cursor cursor)
{
    if (m_window && cursor)
        XDefineCursor(x(), m_window, cursor);
    const Cursor old = std::exchange(m_cursor, cursor);
    if (old && old != cursor && old != m_empty)
        XFreeCursor(x(), old);
}

void X11Input::showShape(PointerShape shape)
{
    for (const auto look : {shape, PointerShape::Arrow}) {
        for (auto name = themeNames(look); *name; ++name) {
            if (const Cursor cursor = XcursorLibraryLoadCursor(x(), *name)) {
                setCursor(cursor);
                return;
            }
        }
    }
}

void X11Input::showImage(const PointerImage& image, double)
{
    XcursorImage* picture = XcursorImageCreate(image.pixels.width(), image.pixels.height());
    if (!picture)
        return;
    picture->xhot = XcursorDim(image.hotspot.x());
    picture->yhot = XcursorDim(image.hotspot.y());
    for (int y = 0; y < image.pixels.height(); ++y)
        std::copy_n(reinterpret_cast<const XcursorPixel*>(image.pixels.constScanLine(y)), image.pixels.width(),
                    picture->pixels + std::ptrdiff_t(y) * image.pixels.width());
    setCursor(XcursorImageLoadCursor(x(), picture));
    XcursorImageDestroy(picture);
}

void X11Input::hide() { setCursor(m_empty); }

void X11Input::release()
{
    // The toolkit says nothing to the server when it believes its arrow is up already.
    showShape(PointerShape::Arrow);
    setCursor(0);
    m_hooks.toolkitPointer();
}

void X11Input::toolkitTookPointer()
{
    post([this] {
        if (m_window && m_cursor)
            XDefineCursor(x(), m_window, m_cursor);
    });
}

// ---------- Keyboard ----------

void X11Input::focusIn()
{
    m_core.focusChanged(true);
    m_down.reset();
    // Ctrl or Shift may be down already. Anything else held was not meant for the game.
    char held[32];
    XQueryKeymap(x(), held);
    for (unsigned code = 8; code < 256; ++code) {
        if (held[code / 8] & (1 << (code % 8)) && modifierOf(keyFromLinux(code - 8)))
            m_core.key(code - 8, 0, true, 0);
    }
    unsigned locks = 0;
    if (XkbGetIndicatorState(x(), XkbUseCoreKbd, &locks) == Success)
        m_core.locksChanged(std::uint8_t(locks & (LockCaps | LockNum | LockScroll)));
}

void X11Input::handleKey(XKeyEvent& key)
{
    const bool down = key.type == KeyPress;
    if (key.keycode < 8 || key.keycode > 255 || (down && m_down.test(key.keycode)))
        return; // a held key repeats, and that must not count as another press
    m_down.set(key.keycode, down);
    const KeySym sym = XkbKeycodeToKeysym(x(), KeyCode(key.keycode), XkbGroupForCoreState(key.state), 0);
    const char latin = sym >= XK_a && sym <= XK_z ? char(sym - XK_a + 'A') : char(0);
    m_core.key(key.keycode - 8, latin, down, std::uint32_t(key.time));
}

void X11Input::grabKeyboard(bool on)
{
    if (on && m_window && !m_keyboardGrabbed)
        m_keyboardGrabbed = XGrabKeyboard(x(), m_window, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess;
    else if (!on && std::exchange(m_keyboardGrabbed, false))
        XUngrabKeyboard(x(), CurrentTime);
}

// ---------- From the interface ----------

void X11Input::setWindow(std::uintptr_t handle)
{
    m_thread.call([this, window = Window(handle)] {
        if (window == m_window)
            return;
        m_core.focusChanged(false);
        if (m_window)
            XSelectInput(x(), m_window, NoEventMask);
        m_inside = false;
        m_window = window;
        if (m_window) {
            XSelectInput(x(), m_window, kWindowEvents);
            Window root, child, focus = 0;
            int rootX, rootY, atX, atY, revert;
            unsigned buttons;
            if (XQueryPointer(x(), m_window, &root, &child, &rootX, &rootY, &atX, &atY, &buttons)) {
                m_inside = QRect({0, 0}, m_size * m_ratio).contains(atX, atY);
                m_stale = true;
            }
            if (XGetInputFocus(x(), &focus, &revert); focus == m_window)
                focusIn();
        }
        XSync(x(), False);
    });
}

void X11Input::setContent(const QMargins&, const QSize& size, double devicePixelRatio)
{
    post([this, size, devicePixelRatio] {
        m_size = size;
        m_ratio = devicePixelRatio;
        m_stale = true;
    });
}

std::unique_ptr<WindowInput> makeX11Input(void* toolkitDisplay, InputCore::Events events, WindowInput::Hooks hooks)
{
    Display* display = XOpenDisplay(DisplayString(static_cast<Display*>(toolkitDisplay)));
    if (!display)
        return nullptr;
    int opcode, event, error, major = 2, minor = 2;
    if (!XQueryExtension(display, "XInputExtension", &opcode, &event, &error) ||
        XIQueryVersion(display, &major, &minor) != Success) {
        qCWarning(lcX11) << "the X server has no XInput 2.2; the mouse will not reach the game";
        XCloseDisplay(display);
        return nullptr;
    }
    return std::make_unique<X11Input>(display, opcode, std::move(events), std::move(hooks));
}

QString x11LayoutName(void* toolkitDisplay)
{
    auto* const display = static_cast<Display*>(toolkitDisplay);
    if (!display) return {}; // drawn without a screen, as in tests
    XkbStateRec state{};
    XkbDescPtr keyboard = XkbAllocKeyboard();
    if (!keyboard)
        return {};
    QString name;
    if (XkbGetState(display, XkbUseCoreKbd, &state) == Success &&
        XkbGetNames(display, XkbGroupNamesMask, keyboard) == Success && keyboard->names->groups[state.group]) {
        if (char* text = XGetAtomName(display, keyboard->names->groups[state.group])) {
            name = QString::fromUtf8(text);
            XFree(text);
        }
    }
    XkbFreeKeyboard(keyboard, 0, True);
    return name;
}

} // namespace kumori
