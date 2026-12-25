#include "input/InputThread.h"
#include "input/PlaceCodes.h"
#include "input/WindowInput.h"

#include <QLoggingCategory>

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace kumori {

Q_LOGGING_CATEGORY(lcWindows, "kumori.input.windows")

namespace {

using namespace std::chrono_literals;
using QWORD = ULONGLONG; // which NEXTRAWINPUTBLOCK needs and no header has

constexpr std::pair<int, std::uint32_t> kModifiers[] = {
    {VK_LSHIFT, KEY_LEFTSHIFT}, {VK_RSHIFT, KEY_RIGHTSHIFT}, {VK_LCONTROL, KEY_LEFTCTRL}, {VK_RCONTROL, KEY_RIGHTCTRL},
    {VK_LMENU, KEY_LEFTALT},    {VK_RMENU, KEY_RIGHTALT},    {VK_LWIN, KEY_LEFTMETA},     {VK_RWIN, KEY_RIGHTMETA},
};
constexpr auto kHoldInterval = 8ms;
// The place of the pointer is asked for once more after it came to rest, because the system may
// report a movement just before it has carried it out.
constexpr auto kSecondLook = 8ms;

struct FreeCursor {
    void operator()(HCURSOR c) const { DestroyCursor(c); }
};
using OwnCursor = std::unique_ptr<std::remove_pointer_t<HCURSOR>, FreeCursor>;

// Tells the window's own thread to put up the pointer in `m_next`.
UINT pointerMessage()
{
    static const UINT id = RegisterWindowMessageW(L"KumoriPointer");
    return id;
}

LPCWSTR systemCursor(PointerShape shape)
{
    switch (shape) {
    case PointerShape::Text: return IDC_IBEAM;
    case PointerShape::Wait: return IDC_WAIT;
    case PointerShape::Cross: return IDC_CROSS;
    case PointerShape::Progress: return IDC_APPSTARTING;
    case PointerShape::ResizeNwse: return IDC_SIZENWSE;
    case PointerShape::ResizeNesw: return IDC_SIZENESW;
    case PointerShape::ResizeEw: return IDC_SIZEWE;
    case PointerShape::ResizeNs: return IDC_SIZENS;
    case PointerShape::Move: return IDC_SIZEALL;
    case PointerShape::Hand: return IDC_HAND;
    case PointerShape::Help: return IDC_HELP;
    default: return IDC_ARROW;
    }
}

OwnCursor cursorFrom(const PointerImage& image)
{
    // Windows wants colour that has not been multiplied by its transparency yet.
    const QImage pixels = image.pixels.convertToFormat(QImage::Format_ARGB32);
    const int w = pixels.width(), h = pixels.height();
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof header;
    header.bV5Width = w;
    header.bV5Height = -h; // the first row on top
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00ff0000;
    header.bV5GreenMask = 0x0000ff00;
    header.bV5BlueMask = 0x000000ff;
    header.bV5AlphaMask = 0xff000000;
    void* bits = nullptr;
    const HDC screen = GetDC(nullptr);
    const HBITMAP colour =
        CreateDIBSection(screen, reinterpret_cast<const BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!colour)
        return nullptr;
    for (int y = 0; y < h; ++y)
        std::memcpy(static_cast<char*>(bits) + std::size_t(y) * w * 4, pixels.constScanLine(y), std::size_t(w) * 4);
    // Not looked at while the picture has transparency of its own, but it has to be there.
    const std::vector<char> clear(std::size_t((w + 15) / 16 * 2) * h, char(0));
    const HBITMAP mask = CreateBitmap(w, h, 1, 1, clear.data());
    ICONINFO info{FALSE, DWORD(image.hotspot.x()), DWORD(image.hotspot.y()), mask, colour};
    OwnCursor made(CreateIconIndirect(&info));
    DeleteObject(mask);
    DeleteObject(colour);
    return made;
}

std::uint8_t locksOn()
{
    return std::uint8_t((GetKeyState(VK_CAPITAL) & 1 ? LockCaps : 0) | (GetKeyState(VK_NUMLOCK) & 1 ? LockNum : 0) |
                        (GetKeyState(VK_SCROLL) & 1 ? LockScroll : 0));
}

// Holding Shift or tapping it five times brings up a question about sticky keys, over the game.
// While a game has the keyboard that shortcut is off; the feature itself is left as it was.
class KeyHelpers {
public:
    ~KeyHelpers() { hush(false); }
    void hush(bool on)
    {
        if (on == m_hushed)
            return;
        m_hushed = on;
        set(m_sticky, SPI_GETSTICKYKEYS, SPI_SETSTICKYKEYS, SKF_STICKYKEYSON, SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY, on);
        set(m_toggle, SPI_GETTOGGLEKEYS, SPI_SETTOGGLEKEYS, TKF_TOGGLEKEYSON, TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY, on);
        set(m_filter, SPI_GETFILTERKEYS, SPI_SETFILTERKEYS, FKF_FILTERKEYSON, FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY, on);
    }

private:
    template <typename T>
    static void set(T& kept, UINT get, UINT put, DWORD inUse, DWORD shortcut, bool hush)
    {
        if (hush) {
            kept = {};
            kept.cbSize = sizeof kept;
            // Someone who uses the feature may want its shortcut, too.
            if (!SystemParametersInfoW(get, sizeof kept, &kept, 0) || kept.dwFlags & inUse || !(kept.dwFlags & shortcut)) {
                kept.cbSize = 0;
                return;
            }
            T quiet = kept;
            quiet.dwFlags &= ~shortcut;
            SystemParametersInfoW(put, sizeof quiet, &quiet, 0);
        } else if (kept.cbSize) {
            SystemParametersInfoW(put, sizeof kept, &kept, 0);
            kept.cbSize = 0;
        }
    }

    bool m_hushed = false;
    STICKYKEYS m_sticky{};
    TOGGLEKEYS m_toggle{};
    FILTERKEYS m_filter{};
};

} // namespace

// Reads the mouse and keyboard as raw input, on a thread with a queue of its own. Windows moves the
// pointer; this only chooses its picture. Three things go through the window's own thread, because
// Windows has them nowhere else: the pointer's picture, the wheel (touchpads scroll without raw
// input) and which window has the keyboard.
class WindowsInput final : public WindowInput {
public:
    WindowsInput(InputCore::Events events, Hooks hooks);
    ~WindowsInput() override;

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
    // On the input thread.
    void run();
    void listen(bool on);
    void readRaw();
    void handleMouse(const RAWMOUSE& mouse, HANDLE device);
    void handleKey(const RAWKEYBOARD& key);
    void key(std::uint8_t scan, bool extended, bool down, DWORD time);
    void readModifiers();
    bool overWindow() const;
    void settle();
    void hold();
    std::optional<RECT> middle() const;
    void show(HCURSOR cursor, OwnCursor owned = nullptr);
    void hook(bool on);
    static LRESULT CALLBACK keyboardHook(int code, WPARAM what, LPARAM data);

    // On the window's thread.
    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR self);
    std::optional<LRESULT> windowMessage(HWND window, UINT message, WPARAM w, LPARAM l);
    void putUp(HWND window);
    void focus(bool on);

    Hooks m_hooks;
    InputCore m_core;

    HWND m_window = nullptr;
    HWND m_own = nullptr; // receives raw input, never seen
    double m_ratio = 1;

    bool m_listening = false, m_catchUp = false;
    bool m_stale = false;
    std::optional<InputCore::Clock::time_point> m_lookAgain;
    bool m_locked = false;
    std::optional<POINT> m_place; // in the window, where the pointer was last seen before it was locked
    InputCore::Clock::time_point m_heldAt{};
    std::map<HANDLE, POINT> m_places; // for devices that report a place instead of movement
    std::vector<std::uint64_t> m_buffer;
    HHOOK m_hook = nullptr;
    std::set<DWORD> m_kept; // keys the desktop has not heard of
    KeyHelpers m_helpers;
    std::atomic<DWORD> m_lastRaw{0};

    // What the pointer should look like, from the input thread to the window's.
    struct Look {
        bool ours = false;
        HCURSOR cursor = nullptr; // null is no pointer at all
        OwnCursor owned;
    };
    std::mutex m_lock;
    std::optional<Look> m_next;

    // The window thread's own.
    HWND m_watched = nullptr;
    Look m_look;

    InputThread m_thread;

    static WindowsInput* s_hooked; // hooks carry no pointer of ours; only the input thread sets it
};

WindowsInput* WindowsInput::s_hooked = nullptr;

WindowsInput::WindowsInput(InputCore::Events events, Hooks hooks)
    : m_hooks(std::move(hooks)), m_core(*this, std::move(events)), m_buffer(8 * 1024)
{
    m_thread.start([this] { run(); });
}

WindowsInput::~WindowsInput()
{
    setWindow(0);
    m_thread.stop();
}

void WindowsInput::run()
{
    m_own = CreateWindowExW(0, L"Message", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    while (!m_thread.stopping()) {
        // Marks everything so far as seen, so that waiting ends for what comes from here on.
        GetQueueStatus(QS_ALLINPUT);
        readRaw();
        // Raw input that has come in since stays in the queue for the next time round.
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, WM_INPUT - 1, PM_REMOVE) ||
               PeekMessageW(&message, nullptr, WM_INPUT + 1, UINT(-1), PM_REMOVE))
            DispatchMessageW(&message);
        if (std::exchange(m_catchUp, false))
            readModifiers();
        settle();
        const auto now = InputCore::Clock::now();
        auto wake = m_core.flush(now);
        if (m_lookAgain && (!wake || *m_lookAgain < *wake))
            wake = m_lookAgain;
        m_thread.wait(wake);
        m_thread.runPosted();
    }
    listen(false);
    hook(false);
    DestroyWindow(m_own);
    m_own = nullptr;
}

// Only while the game has the mouse and keyboard. Without the flag for the background nothing
// comes while another program is in front either.
void WindowsInput::listen(bool on)
{
    if (on == m_listening || (on && !m_own))
        return;
    const DWORD flags = on ? 0 : RIDEV_REMOVE;
    const HWND target = on ? m_own : nullptr;
    const RAWINPUTDEVICE devices[] = {{1, 2, flags, target}, {1, 6, flags, target}}; // mouse, keyboard
    if (!RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE)))
        qCWarning(lcWindows) << "raw input could not be turned" << (on ? "on" : "off") << GetLastError();
    m_listening = on;
    m_catchUp = on;
    // Nothing says when these come up from here on.
    if (!on)
        for (const auto& [vk, code] : kModifiers)
            m_core.key(code, 0, false, 0);
    m_stale = on;
    m_places.clear();
    m_helpers.hush(on);
}

void WindowsInput::readRaw()
{
    while (m_listening) {
        UINT size = UINT(m_buffer.size() * sizeof(m_buffer[0]));
        auto* raw = reinterpret_cast<RAWINPUT*>(m_buffer.data());
        const UINT count = GetRawInputBuffer(raw, &size, sizeof(RAWINPUTHEADER));
        if (count == 0 || count == UINT(-1))
            return;
        m_lastRaw.store(GetTickCount(), std::memory_order_relaxed);
        for (UINT i = 0; i < count; ++i) {
            if (raw->header.dwType == RIM_TYPEMOUSE)
                handleMouse(raw->data.mouse, raw->header.hDevice);
            else if (raw->header.dwType == RIM_TYPEKEYBOARD)
                handleKey(raw->data.keyboard);
            raw = NEXTRAWINPUTBLOCK(raw);
        }
    }
}

// ---------- Pointer ----------

void WindowsInput::handleMouse(const RAWMOUSE& mouse, HANDLE device)
{
    double dx = mouse.lLastX, dy = mouse.lLastY;
    if (mouse.usFlags & MOUSE_MOVE_ABSOLUTE) {
        // A tablet, a virtual machine or a remote desktop: a place on a grid of 65536 by 65536.
        const bool all = mouse.usFlags & MOUSE_VIRTUAL_DESKTOP;
        const POINT at{mouse.lLastX, mouse.lLastY};
        const auto [known, isNew] = m_places.try_emplace(device, at);
        const POINT last = std::exchange(known->second, at);
        dx = (at.x - last.x) * GetSystemMetrics(all ? SM_CXVIRTUALSCREEN : SM_CXSCREEN) / 65535.0;
        dy = (at.y - last.y) * GetSystemMetrics(all ? SM_CYVIRTUALSCREEN : SM_CYSCREEN) / 65535.0;
    }
    if (dx != 0 || dy != 0) {
        m_stale = true;
        if (m_locked)
            m_core.pointerBy(dx, dy);
    }
    if (!mouse.usButtonFlags)
        return;
    // Raw input names the button that was pressed, not the one it stands for.
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON);
    const auto left = swapped ? MouseButton::Right : MouseButton::Left;
    const auto right = swapped ? MouseButton::Left : MouseButton::Right;
    const struct {
        USHORT flag;
        MouseButton button;
        bool down;
    } changes[] = {
        {RI_MOUSE_LEFT_BUTTON_DOWN, left, true},
        {RI_MOUSE_LEFT_BUTTON_UP, left, false},
        {RI_MOUSE_RIGHT_BUTTON_DOWN, right, true},
        {RI_MOUSE_RIGHT_BUTTON_UP, right, false},
        {RI_MOUSE_MIDDLE_BUTTON_DOWN, MouseButton::Middle, true},
        {RI_MOUSE_MIDDLE_BUTTON_UP, MouseButton::Middle, false},
        {RI_MOUSE_BUTTON_4_DOWN, MouseButton::Back, true},
        {RI_MOUSE_BUTTON_4_UP, MouseButton::Back, false},
        {RI_MOUSE_BUTTON_5_DOWN, MouseButton::Forward, true},
        {RI_MOUSE_BUTTON_5_UP, MouseButton::Forward, false},
    };
    for (const auto& c : changes) {
        if (!(mouse.usButtonFlags & c.flag) || (c.down && !overWindow()))
            continue;
        m_stale = true;
        settle();
        m_core.button(c.button, c.down);
    }
}

// Whether a press now would land on the picture's window rather than its title bar or another
// window above it.
bool WindowsInput::overWindow() const
{
    if (m_locked)
        return true;
    POINT at;
    RECT inside;
    if (!m_window || !GetCursorPos(&at) || WindowFromPoint(at) != m_window || !GetClientRect(m_window, &inside))
        return false;
    ScreenToClient(m_window, &at);
    return PtInRect(&inside, at);
}

// Asks where the pointer is, once for however much movement came in.
void WindowsInput::settle()
{
    if (m_locked) {
        hold();
        return;
    }
    const auto now = InputCore::Clock::now();
    if (m_stale)
        m_lookAgain = now + kSecondLook;
    else if (m_lookAgain && *m_lookAgain <= now)
        m_lookAgain.reset();
    else
        return;
    m_stale = false;
    POINT at;
    if (m_window && GetCursorPos(&at) && ScreenToClient(m_window, &at)) {
        m_place = at;
        m_core.pointerAt(QPointF(at.x, at.y) / m_ratio);
    }
}

std::optional<RECT> WindowsInput::middle() const
{
    RECT inside;
    if (!m_window || !GetClientRect(m_window, &inside))
        return {};
    POINT at{inside.right / 2, inside.bottom / 2};
    ClientToScreen(m_window, &at);
    return RECT{at.x, at.y, at.x + 1, at.y + 1};
}

// Keeps the hidden pointer in the middle of the window. It must not reach another window, where a
// click would land. Windows lifts the limit by itself now and then, so it is looked after.
void WindowsInput::hold()
{
    const auto now = InputCore::Clock::now();
    if (!m_stale || now - m_heldAt < kHoldInterval || GetForegroundWindow() != m_window)
        return;
    m_heldAt = now;
    m_stale = false;
    const auto want = middle();
    RECT is;
    if (want && !(GetClipCursor(&is) && EqualRect(&is, &*want)))
        ClipCursor(&*want);
}

void WindowsInput::lock()
{
    m_locked = m_stale = true;
    m_heldAt = {};
    m_lookAgain.reset();
    hold();
}

void WindowsInput::unlock(std::optional<QPointF> at)
{
    m_locked = false;
    // Another program may have set a limit of its own by now.
    const auto ours = middle();
    RECT is;
    const bool front = GetForegroundWindow() == m_window;
    if (front || (ours && GetClipCursor(&is) && EqualRect(&is, &*ours)))
        ClipCursor(nullptr);
    if (at)
        m_place = POINT{std::lround(at->x() * m_ratio), std::lround(at->y() * m_ratio)};
    if (m_window && m_place && (at || front)) {
        POINT place = *m_place;
        ClientToScreen(m_window, &place);
        SetCursorPos(place.x, place.y);
    }
    m_stale = true;
}

// ---------- The pointer's picture ----------

void WindowsInput::show(HCURSOR cursor, OwnCursor owned)
{
    {
        const std::lock_guard hold(m_lock);
        m_next = Look{true, cursor, std::move(owned)};
    }
    PostMessageW(m_window, pointerMessage(), 0, 0);
    listen(true);
}

void WindowsInput::showShape(PointerShape shape) { show(LoadCursorW(nullptr, systemCursor(shape))); }

void WindowsInput::showImage(const PointerImage& image, double)
{
    auto cursor = cursorFrom(image);
    if (!cursor) {
        showShape(PointerShape::Arrow);
        return;
    }
    const HCURSOR handle = cursor.get();
    show(handle, std::move(cursor));
}

void WindowsInput::hide() { show(nullptr); }

void WindowsInput::release()
{
    listen(false);
    {
        const std::lock_guard hold(m_lock);
        m_next = Look{};
    }
    PostMessageW(m_window, pointerMessage(), 0, 0);
    m_hooks.toolkitPointer();
}

void WindowsInput::toolkitTookPointer()
{
    // The toolkit set its picture just now, on this thread, or is about to. The first is put right
    // at once, before anyone sees it, and the second right after.
    if (!m_watched)
        return;
    if (m_look.ours)
        putUp(m_watched);
    PostMessageW(m_watched, pointerMessage(), 0, 0);
}

void WindowsInput::putUp(HWND window)
{
    POINT at;
    RECT inside;
    if (!GetCursorPos(&at) || WindowFromPoint(at) != window || !GetClientRect(window, &inside))
        return;
    ScreenToClient(window, &at);
    if (PtInRect(&inside, at))
        SetCursor(m_look.ours ? m_look.cursor : LoadCursorW(nullptr, IDC_ARROW));
}

// ---------- Keyboard ----------

void WindowsInput::handleKey(const RAWKEYBOARD& key)
{
    // Keys that Windows makes up around others, and a keyboard with too many keys down.
    if (key.VKey >= 0xff || key.MakeCode == KEYBOARD_OVERRUN_MAKE_CODE)
        return;
    const bool down = !(key.Flags & RI_KEY_BREAK);
    if (key.Flags & RI_KEY_E1) {
        // Pause comes as a code of its own, in two parts.
        if (key.MakeCode == 0x1d)
            m_core.key(KEY_PAUSE, 0, down, GetTickCount());
        return;
    }
    auto scan = key.MakeCode;
    bool extended = key.Flags & RI_KEY_E0;
    if (!scan) { // sent by a program that only named the key
        const UINT found = MapVirtualKeyW(key.VKey, MAPVK_VK_TO_VSC_EX);
        scan = USHORT(found & 0xff);
        extended = (found >> 8) == 0xe0;
    }
    this->key(std::uint8_t(scan), extended, down, GetTickCount());
}

void WindowsInput::key(std::uint8_t scan, bool extended, bool down, DWORD time)
{
    const std::uint32_t code = linuxFromScan(scan, extended);
    if (!code)
        return;
    // The layout belongs to the window's thread; this one never hears of a change.
    const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(m_window, nullptr));
    const UINT vk = extended ? 0 : MapVirtualKeyExW(scan, MAPVK_VSC_TO_VK, layout);
    m_core.key(code, vk >= 'A' && vk <= 'Z' ? char(vk) : char(0), down, time);
}

// Ctrl or Shift may be down already. Anything else held was not meant for the game.
void WindowsInput::readModifiers()
{
    for (const auto& [vk, code] : kModifiers)
        m_core.key(code, 0, GetAsyncKeyState(vk) & 0x8000, 0);
}

void WindowsInput::grabKeyboard(bool on) { hook(on); }

void WindowsInput::hook(bool on)
{
    if (on && !m_hook) {
        s_hooked = this;
        m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardHook, GetModuleHandleW(nullptr), 0);
    } else if (!on && m_hook) {
        UnhookWindowsHookEx(std::exchange(m_hook, nullptr));
        s_hooked = nullptr;
        m_kept.clear();
    }
}

// The combinations the desktop acts on itself. They are taken out here and given to the game;
// everything else goes the normal way.
LRESULT CALLBACK WindowsInput::keyboardHook(int code, WPARAM what, LPARAM data)
{
    WindowsInput* self = s_hooked;
    if (code == HC_ACTION && self && self->m_window && GetForegroundWindow() == self->m_window) {
        const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        const bool down = !(key.flags & LLKHF_UP), alt = key.flags & LLKHF_ALTDOWN;
        const bool ctrl = GetAsyncKeyState(VK_CONTROL) & 0x8000;
        const bool desktops = key.vkCode == VK_LWIN || key.vkCode == VK_RWIN || (key.vkCode == VK_TAB && alt) ||
                              (key.vkCode == VK_ESCAPE && (alt || ctrl));
        const bool kept = down ? desktops : self->m_kept.contains(key.vkCode);
        if (kept) {
            if (down)
                self->m_kept.insert(key.vkCode);
            else
                self->m_kept.erase(key.vkCode);
            self->key(std::uint8_t(key.scanCode), key.flags & LLKHF_EXTENDED, down, key.time);
            return 1;
        }
    }
    return CallNextHookEx(nullptr, code, what, data);
}

// ---------- From the interface ----------

void WindowsInput::setWindow(std::uintptr_t handle)
{
    const HWND window = reinterpret_cast<HWND>(handle);
    if (window == m_watched)
        return;
    if (m_watched) {
        RemoveWindowSubclass(m_watched, windowProc, 1);
        if (std::exchange(m_look, {}).ours)
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    }
    m_watched = window;
    m_thread.call([this, window] {
        if (m_window && !window)
            m_core.focusChanged(false);
        m_window = window;
        m_stale = true;
    });
    if (window) {
        SetWindowSubclass(window, windowProc, 1, reinterpret_cast<DWORD_PTR>(this));
        focus(GetFocus() == window);
        // Asked for before there was a window to tell.
        PostMessageW(window, pointerMessage(), 0, 0);
    }
}

void WindowsInput::setContent(const QMargins&, const QSize&, double devicePixelRatio)
{
    post([this, devicePixelRatio] {
        m_ratio = devicePixelRatio;
        m_stale = true; // the window may have moved under the pointer
    });
}

void WindowsInput::focus(bool on)
{
    post([this, on, locks = locksOn()] {
        m_core.focusChanged(on);
        if (on)
            m_core.locksChanged(locks);
    });
}

LRESULT CALLBACK WindowsInput::windowProc(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR self)
{
    if (const auto answer = reinterpret_cast<WindowsInput*>(self)->windowMessage(window, message, w, l))
        return *answer;
    return DefSubclassProc(window, message, w, l);
}

std::optional<LRESULT> WindowsInput::windowMessage(HWND window, UINT message, WPARAM w, LPARAM l)
{
    if (message == pointerMessage()) {
        std::optional<Look> next;
        {
            const std::lock_guard hold(m_lock);
            next = std::exchange(m_next, std::nullopt);
        }
        const bool had = m_look.ours;
        Look old;
        if (next)
            old = std::exchange(m_look, std::move(*next));
        if (m_look.ours || had)
            putUp(window);
        return 0; // the old picture goes now that it is no longer up
    }
    switch (message) {
    case WM_SETCURSOR:
        if (m_look.ours && LOWORD(l) == HTCLIENT) {
            SetCursor(m_look.cursor);
            return TRUE;
        }
        break;
    case WM_SETFOCUS: focus(true); break;
    case WM_KILLFOCUS: focus(false); break;
    case WM_MOUSEWHEEL:
        if (m_look.ours)
            post([this, delta = GET_WHEEL_DELTA_WPARAM(w)] { m_core.wheel(delta); });
        break;
    case WM_MOUSEMOVE:
        // Pens and touch move the pointer without raw input.
        if (m_look.ours && GetTickCount() - m_lastRaw.load(std::memory_order_relaxed) > 30)
            post([this] { m_stale = true; });
        break;
    case WM_KEYDOWN:
    case WM_KEYUP:
        if (w == VK_CAPITAL || w == VK_NUMLOCK || w == VK_SCROLL)
            post([this, locks = locksOn()] { m_core.locksChanged(locks); });
        break;
    case WM_SYSCOMMAND:
        // Alt on its own would open the window's menu, which stops everything until it is closed.
        if (m_look.ours && (w & 0xfff0) == SC_KEYMENU)
            return 0;
        // Alt+F4 is the game's, or a shortcut to end it. The window's own button still closes it.
        if (m_look.ours && (w & 0xfff0) == SC_CLOSE && GetKeyState(VK_F4) < 0)
            return 0;
        break;
    }
    return {};
}

std::unique_ptr<WindowInput> makeWindowsInput(InputCore::Events events, WindowInput::Hooks hooks)
{
    return std::make_unique<WindowsInput>(std::move(events), std::move(hooks));
}

} // namespace kumori
