#include "input/InputCore.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace kumori {

namespace {

// Mice report up to 8000 times a second. Past 1000 records a second the rig gains nothing and the
// connection carries more headers than movement, so what comes in between is added up.
constexpr auto kSendInterval = std::chrono::milliseconds(1);
constexpr auto kRetry = std::chrono::milliseconds(50);

std::int16_t takeWhole(double& amount)
{
    const double whole = std::clamp(std::trunc(amount), -32768.0, 32767.0);
    amount -= whole;
    return std::int16_t(whole);
}

} // namespace

InputCore::InputCore(PointerBackend& backend, Events events) : m_backend(backend), m_events(std::move(events)) {}

void InputCore::setLink(std::shared_ptr<InputLink> link)
{
    if (link == m_link)
        return;
    const bool wasRelative = relative();
    releaseHeld();
    m_link = std::move(link);
    m_rig.reset();
    if (m_link)
        m_rig.emplace(m_link);
    m_cursor.reset();
    m_heardCursor = false;
    // A native rig paints its pointer into the video until it is told not to, and it is only told
    // once it has shown that it reports the pointer.
    m_drawnInVideo = m_wantInVideo = m_link && m_link->route() == InputLink::Route::Nvst;
    m_sentAt = {-1, -1};
    m_sentLocks.reset();
    m_pointerDirty = true;
    if (wasRelative)
        m_events.relativeChanged(false);
    update();
}

void InputCore::setPicture(const QRectF& rect, const QSize& streamSize, double devicePixelRatio)
{
    if (!qFuzzyCompare(m_ratio, devicePixelRatio))
        m_pointerDirty = true;
    m_picture = rect;
    m_stream = streamSize;
    m_ratio = devicePixelRatio;
    m_sentAt = {-1, -1};
    update();
}

void InputCore::setMenuOpen(bool open)
{
    m_menuOpen = open;
    update();
}

void InputCore::setKeyboardGrab(bool on)
{
    m_grab = on;
    if (m_active)
        m_backend.grabKeyboard(on);
}

void InputCore::typeText(const std::string& utf8)
{
    if (m_rig && m_rig->ready())
        m_rig->text(utf8);
}

void InputCore::tap(std::uint16_t vk)
{
    if (!m_rig || !m_rig->ready())
        return;
    m_rig->key(vk, 0, true);
    m_rig->key(vk, 0, false);
}

void InputCore::cursorMessage(InputLink::CursorSource source, std::span<const std::uint8_t> bytes)
{
    using Source = InputLink::CursorSource;
    const auto message = source == Source::Channel         ? readChannelCursor(bytes)
                         : source == Source::SystemCommand ? readSystemCursor(bytes)
                                                           : readBitmapCursor(bytes);
    const bool wasRelative = relative();
    m_heardCursor = true;
    if (!message) {
        // The game has a pointer of its own that cannot be read. The rig can still draw it, which
        // is slower but never the wrong pointer.
        if (source == Source::BitmapCommand) {
            m_events.unknownPointer(bytes);
            m_wantInVideo = !wasRelative;
        }
    } else if (m_cursor.apply(*message) == CursorModel::Result::Applied) {
        m_wantInVideo = false;
    }
    m_pointerDirty = true;
    if (wasRelative != relative()) {
        m_dx = m_dy = 0;
        m_moved = false;
        m_sentAt = {-1, -1};
        m_events.relativeChanged(relative());
    }
    update();
}

void InputCore::focusChanged(bool focused)
{
    m_focused = focused;
    if (!focused)
        m_heldModifiers.clear();
    update();
}

void InputCore::pointerAt(QPointF inWindow)
{
    m_at = inWindow;
    if (m_active && !relative())
        m_moved = true;
}

void InputCore::pointerBy(double dx, double dy)
{
    if (!m_active || !relative())
        return;
    m_dx += dx;
    m_dy += dy;
}

void InputCore::button(MouseButton button, bool down)
{
    if (down ? !m_active || m_buttons.contains(button) : !m_buttons.contains(button))
        return;
    sendMovement();
    // The place of the click travels with the click, on the lane that keeps their order.
    if (!relative())
        sendPosition(true);
    if (down)
        m_buttons.insert(button);
    else
        m_buttons.erase(button);
    m_rig->button(button, down);
    m_events.activity();
}

void InputCore::wheel(double delta)
{
    if (!m_active)
        return;
    sendMovement();
    m_wheel += delta;
    if (const auto whole = takeWhole(m_wheel)) {
        m_rig->wheel(whole);
        m_events.activity();
    }
}

void InputCore::key(std::uint32_t linuxCode, char latin, bool down, std::uint32_t time)
{
    const std::uint16_t vk = keyFromLinux(linuxCode);
    if (!vk || isLockKey(vk))
        return;
    const std::uint16_t own = modifierOf(vk);
    if (own && down)
        m_heldModifiers.insert(vk);
    else if (own)
        m_heldModifiers.erase(vk);
    if (!down) {
        if (!m_keys.erase(vk))
            return;
        if (own && std::ranges::none_of(m_keys, [own](auto held) { return modifierOf(held) == own; }))
            m_modifiers &= ~own;
        m_rig->key(vk, m_modifiers & ~own, false);
        return;
    }
    if (!m_active || m_keys.contains(vk))
        return; // a held key repeats here; Windows does that by itself over there
    if (!own) {
        const auto action = findShortcut(m_shortcuts, m_modifiers, latin ? std::uint16_t(latin) : vk);
        if (action && (*action != StreamAction::Paste || m_canPaste)) {
            m_events.action(*action, time);
            return;
        }
    }
    sendMovement();
    press(vk);
    m_events.activity();
}

void InputCore::press(std::uint16_t vk)
{
    const std::uint16_t own = modifierOf(vk);
    m_keys.insert(vk);
    m_modifiers |= own;
    m_rig->key(vk, m_modifiers & ~own, true);
}

void InputCore::locksChanged(std::uint8_t state)
{
    m_locks = state;
    if (m_active)
        sendLocks();
}

std::optional<InputCore::Clock::time_point> InputCore::flush(Clock::time_point now)
{
    std::optional<Clock::time_point> again;
    if (m_rig && !m_active && !m_menuOpen && m_focused) {
        update(); // the rig may have said hello since
        if (!m_active)
            again = now + kRetry;
    }
    if (m_rig && m_drawnInVideo != m_wantInVideo) {
        if (m_rig->drawPointerInVideo(m_wantInVideo)) {
            m_drawnInVideo = m_wantInVideo;
            m_pointerDirty = true;
            update();
        } else {
            again = now + kRetry;
        }
    }
    const bool waiting = m_moved || std::abs(m_dx) >= 1 || std::abs(m_dy) >= 1;
    if (waiting) {
        if (now - m_lastSent < kSendInterval)
            return m_lastSent + kSendInterval;
        sendMovement();
        m_lastSent = now;
    }
    return again;
}

void InputCore::update()
{
    const bool active = m_rig && m_rig->ready() && m_focused && !m_menuOpen && !m_picture.isEmpty() && !m_stream.isEmpty();
    if (active != m_active) {
        if (!active)
            releaseHeld();
        m_active = active;
        m_pointerDirty = true;
        m_backend.grabKeyboard(active && m_grab);
        m_events.activeChanged(active);
        if (active) {
            m_sentLocks.reset();
            sendLocks();
            for (const auto vk : m_heldModifiers)
                press(vk);
            // The pointer may have moved while the game was not listening.
            m_moved = m_at && !relative();
            m_sentAt = {-1, -1};
        }
    }
    if (m_pointerDirty) {
        m_pointerDirty = false;
        showPointer();
    }
}

void InputCore::showPointer()
{
    const Shown before = m_shown;
    if (!m_active)
        m_shown = Shown::Toolkit;
    else if (relative())
        m_shown = Shown::Locked;
    else if (m_drawnInVideo)
        m_shown = Shown::Hidden;
    else
        m_shown = m_cursor.image() ? Shown::Image : Shown::Shape;

    const auto reappearance = m_cursor.takeReappearance();
    if (before == Shown::Locked && m_shown != Shown::Locked) {
        std::optional<QPointF> at;
        if (reappearance && m_active) {
            at = QPointF(m_picture.x() + reappearance->x() * m_picture.width(),
                         m_picture.y() + reappearance->y() * m_picture.height());
            m_at = at;
        }
        m_backend.unlock(at);
    }
    switch (m_shown) {
    case Shown::Nothing: break;
    case Shown::Toolkit:
        if (before != m_shown)
            m_backend.release();
        break;
    case Shown::Hidden: m_backend.hide(); break;
    case Shown::Locked:
        m_backend.hide();
        if (before != m_shown)
            m_backend.lock();
        break;
    case Shown::Shape: m_backend.showShape(m_cursor.shape()); break;
    case Shown::Image: m_backend.showImage(fitToScreen(*m_cursor.image(), m_ratio), m_ratio); break;
    }
}

void InputCore::releaseHeld()
{
    if (m_rig && m_rig->ready()) {
        for (const auto vk : m_keys) {
            m_modifiers &= ~modifierOf(vk);
            m_rig->key(vk, m_modifiers, false);
        }
        for (const auto button : m_buttons)
            m_rig->button(button, false);
    }
    m_keys.clear();
    m_buttons.clear();
    m_modifiers = 0;
    m_moved = false;
    m_dx = m_dy = m_wheel = 0;
}

void InputCore::sendMovement()
{
    if (relative()) {
        while (std::abs(m_dx) >= 1 || std::abs(m_dy) >= 1) {
            const auto dx = takeWhole(m_dx);
            const auto dy = takeWhole(m_dy);
            m_rig->moveBy(dx, dy);
            m_events.activity();
        }
    } else if (m_moved) {
        m_moved = false;
        sendPosition(false);
    }
}

void InputCore::sendPosition(bool ordered)
{
    if (!m_at)
        return;
    // Positions go out in the game's own pixels, so where the tip of the pointer is on this screen
    // is exactly where the game sees it.
    const auto along = [](double at, double start, double length, int pixels) {
        return std::clamp(int(std::floor((at - start) / length * pixels + 1e-4)), 0, pixels - 1);
    };
    const QPoint place(along(m_at->x(), m_picture.x(), m_picture.width(), m_stream.width()),
                       along(m_at->y(), m_picture.y(), m_picture.height(), m_stream.height()));
    if (place == m_sentAt && !ordered)
        return;
    if (m_rig->moveTo(std::uint16_t(place.x()), std::uint16_t(place.y()), std::uint16_t(m_stream.width()),
                      std::uint16_t(m_stream.height()), ordered))
        m_sentAt = place;
    if (!ordered)
        m_events.activity();
}

void InputCore::sendLocks()
{
    if (m_sentLocks != m_locks && m_rig->locks(m_locks | LocksKnown))
        m_sentLocks = m_locks;
}

} // namespace kumori
