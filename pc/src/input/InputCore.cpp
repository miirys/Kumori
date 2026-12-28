#include "input/InputCore.h"

#include <QLineF>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kumori {

namespace {

// Mice report up to 8000 times a second. Past 1000 records a second the rig gains nothing and the
// connection carries more headers than movement, so what comes in between is added up.
constexpr auto kSendInterval = std::chrono::milliseconds(1);
constexpr auto kRetry = std::chrono::milliseconds(50);
// Native rigs take places on a lane that may lose or swap them. If that befell the last one, the rig's
// pointer would rest somewhere else, with the wrong look, until the mouse moves again.
constexpr auto kRest = std::chrono::milliseconds(40);
// How soon after a drop the rig has to hide its pointer for it to count as a gap, and how long the
// gap may last. Both include the way to the rig and back.
constexpr auto kDropAnswer = std::chrono::milliseconds(1000);
constexpr auto kLongestGap = std::chrono::milliseconds(1000);
constexpr double kDragDistance = 8;
// Launchers hide the pointer for a moment while they start, whatever the mouse does. A game that
// goes into mouse-look mostly does so at a key or a button, and then nothing is held back.
constexpr auto kShortGap = std::chrono::milliseconds(700);
constexpr auto kPressAnswer = std::chrono::milliseconds(1000);
// Some games hide the pointer for a few milliseconds at a time while something is dragged, many times
// over. Locking it for each of those would pull it back to where the rig last saw it.
constexpr auto kBlink = std::chrono::milliseconds(50);
// A left click starts launchers and mouse-look alike. In a launcher the mouse then mostly rests, so
// once it moves this far the pointer is let go of.
constexpr double kLookDistance = 24;
// What tells mouse-look from a launcher that has no pointer for a while: it lasts, and the mouse is used.
constexpr auto kSurelyLook = std::chrono::seconds(2);
constexpr double kSurelyLooked = 400;

std::int16_t takeWhole(double& amount)
{
    const double whole = std::clamp(std::trunc(amount), -32768.0, 32767.0);
    amount -= whole;
    return std::int16_t(whole);
}

} // namespace

InputCore::InputCore(PointerBackend& backend, Events events, std::function<Clock::time_point()> clock)
    : m_backend(backend), m_events(std::move(events)), m_clock(std::move(clock))
{
}

void InputCore::setLink(std::shared_ptr<InputLink> link)
{
    if (link == m_link)
        return;
    releaseHeld();
    m_pending.clear();
    m_link = std::move(link);
    m_rig.reset();
    if (m_link)
        m_rig.emplace(m_link);
    m_cursor.reset();
    // A native rig paints its pointer into the video until it is told not to, and it is only told
    // once it has shown that it reports the pointer.
    m_drawnInVideo = m_wantInVideo = m_link && m_link->route() == InputLink::Route::Nvst;
    m_sentAt = {-1, -1};
    m_sentLocks.reset();
    m_pointerDirty = true;
    m_lingerUntil.reset();
    m_lockedAt.reset();
    m_looks = false;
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
    if (m_rig && m_rig->ready() && m_pending.empty())
        m_rig->text(utf8);
}

void InputCore::tap(std::uint16_t vk)
{
    if (!m_rig || !m_rig->ready())
        return;
    send({.key = vk, .down = true});
    send({.key = vk});
}

void InputCore::cursorMessage(InputLink::CursorSource source, std::span<const std::uint8_t> bytes)
{
    using Source = InputLink::CursorSource;
    const auto message = source == Source::Channel         ? readChannelCursor(bytes)
                         : source == Source::SystemCommand ? readSystemCursor(bytes)
                                                           : readBitmapCursor(bytes);
    const bool wasRelative = relative(), wasVisible = m_cursor.visible();
    // When the game has a pointer of its own that cannot be read, the rig can still draw it, which is
    // slower but never the wrong pointer.
    if (source == Source::BitmapCommand && (!message || (message->image && message->image->pixels.isNull())))
        m_events.unknownPointer(bytes);
    if (message) {
        m_cursor.apply(*message);
        // Out of the video on "hidden" too: a rig that says so tells the next change as well.
        m_wantInVideo = source == Source::BitmapCommand && m_cursor.unreadable();
    } else if (source == Source::BitmapCommand) {
        m_wantInVideo = !wasRelative;
    }
    if (m_cursor.visible()) {
        if (const auto since = std::exchange(m_lockedAt, std::nullopt); since && m_clock() - *since >= kSurelyLook && m_looked >= kSurelyLooked)
            m_looks = true;
        if (std::exchange(m_lingerUntil, std::nullopt))
            m_cursor.takeReappearance(); // it never went away, and the player has it
    } else if (wasVisible && m_active) {
        const auto now = m_clock();
        if (m_dropped && now - *m_dropped < kDropAnswer)
            holdPointer(now + kLongestGap, m_looks);
        else if (!m_looks && relative() && m_buttons.empty() && m_keys.empty() && (!m_pressed || now - *m_pressed >= kPressAnswer))
            holdPointer(now + kShortGap, m_clicked && now - *m_clicked < kPressAnswer);
        else if (relative())
            holdPointer(now + kBlink, false);
    }
    m_pointerDirty = true;
    if (wasRelative != relative()) {
        m_dx = m_dy = 0;
        // Coming back without a place, the rig's pointer is wherever the movement took it.
        m_moved = m_active && !relative() && m_at;
        m_sentAt = {-1, -1};
        m_restAt.reset();
        m_dragFrom.reset();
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

void InputCore::setSteered(bool on)
{
    if (on == m_steered)
        return;
    m_steered = on;
    if (on)
        steer(0, 0);
    m_pointerDirty = true;
    update();
}

void InputCore::steer(double dx, double dy)
{
    if (!m_active)
        return;
    if (relative()) {
        if (dx || dy)
            stopLingering();
        m_dx += dx;
        m_dy += dy;
        return;
    }
    const auto from = m_at.value_or(m_picture.center());
    m_at = QPointF(std::clamp(from.x() + dx * m_picture.width() / m_stream.width(), m_picture.left(), m_picture.right()),
                   std::clamp(from.y() + dy * m_picture.height() / m_stream.height(), m_picture.top(), m_picture.bottom()));
    m_moved = true;
    if (!std::exchange(m_steered, true)) {
        m_pointerDirty = true;
        update();
    } else if (m_shown == Shown::Steered) {
        saySteered();
    }
}

void InputCore::saySteered()
{
    if (!m_events.steered)
        return;
    if (m_shown != Shown::Steered || !m_cursor.visible())
        m_events.steered(std::nullopt, PointerShape::Hidden, {});
    else
        m_events.steered(m_at, m_cursor.shape(), m_cursor.image() ? fitToScreen(*m_cursor.image(), m_ratio) : PointerImage{});
}

void InputCore::pointerAt(QPointF inWindow)
{
    const auto was = std::exchange(m_mouseAt, inWindow);
    if (m_steered) {
        // Lying still, or bumped: the controller keeps it.
        if (was && QLineF(*was, inWindow).length() < 2)
            return;
        m_steered = false;
        m_pointerDirty = true;
        update();
    }
    const auto before = std::exchange(m_at, inWindow);
    if (m_active && relative() && m_lingerUntil && before) {
        m_dx += (inWindow.x() - before->x()) / m_picture.width() * m_stream.width();
        m_dy += (inWindow.y() - before->y()) / m_picture.height() * m_stream.height();
        if (m_lookFrom && QLineF(*m_lookFrom, inWindow).length() >= kLookDistance)
            stopLingering();
    }
    if (m_active && !relative())
        m_moved = true;
}

void InputCore::pointerBy(double dx, double dy)
{
    if (!m_active || !relative() || m_lingerUntil)
        return;
    m_looked += std::hypot(dx, dy);
    m_dx += dx;
    m_dy += dy;
}

void InputCore::button(MouseButton button, bool down)
{
    if (down ? !m_active || m_buttons.contains(button) : !m_buttons.contains(button))
        return;
    sendMovement();
    // The place of the click travels with the click, on the lane that keeps their order.
    if (!relative() || m_lingerUntil)
        sendPosition(true);
    if (down)
        m_buttons.insert(button);
    else
        m_buttons.erase(button);
    if (down || button == MouseButton::Left) {
        const auto from = std::exchange(m_dragFrom, std::nullopt);
        m_dropped.reset();
        if (down && button == MouseButton::Left && !relative())
            m_dragFrom = m_at;
        else if (!down && from && m_at && QLineF(*from, *m_at).length() >= kDragDistance)
            m_dropped = m_clock();
    }
    if (button != MouseButton::Left) {
        m_pressed = m_clock();
        stopLingering();
    } else {
        m_clicked = m_clock();
        if (m_lingerUntil && down)
            m_lookFrom = m_at;
    }
    send({.button = button, .down = down});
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
        m_pressed = m_clock(); // some games show their pointer for as long as a key is held
        stopLingering();
        if (own && std::ranges::none_of(m_keys, [own](auto held) { return modifierOf(held) == own; }))
            m_modifiers &= ~own;
        send({.key = vk, .modifiers = std::uint16_t(m_modifiers & ~own)});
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
    // Closing a bag with a key right after dropping something in it does start mouse-look.
    m_dropped.reset();
    m_pressed = m_clock();
    stopLingering();
    sendMovement();
    press(vk);
    m_events.activity();
}

void InputCore::press(std::uint16_t vk)
{
    const std::uint16_t own = modifierOf(vk);
    m_keys.insert(vk);
    m_modifiers |= own;
    send({.key = vk, .modifiers = std::uint16_t(m_modifiers & ~own), .down = true});
}

void InputCore::send(Change change)
{
    // A press that never reached the rig needs no release. Don't play back old clicks.
    if (!change.down) {
        const auto press = std::ranges::find_if(m_pending, [&](const Change& c) {
            return c.down && c.key == change.key && c.button == change.button;
        });
        if (press != m_pending.end()) {
            m_pending.erase(press);
            return;
        }
    }
    m_pending.push_back(change);
    retry();
}

void InputCore::retry()
{
    while (!m_pending.empty() && m_rig->ready()) {
        const auto& c = m_pending.front();
        if (!(c.button ? m_rig->button(*c.button, c.down) : m_rig->key(c.key, c.modifiers, c.down)))
            break;
        m_pending.pop_front();
    }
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
    retry();
    if (!m_pending.empty())
        again = now + kRetry;
    if (m_rig && !m_active && !m_menuOpen && m_focused) {
        update(); // the rig may have said hello since
        if (!m_active)
            again = now + kRetry;
    }
    if (m_rig && m_rig->ready() && m_drawnInVideo != m_wantInVideo) { // waking the input turns it on
        if (m_rig->drawPointerInVideo(m_wantInVideo)) {
            m_drawnInVideo = m_wantInVideo;
            m_pointerDirty = true;
            update();
        } else {
            again = now + kRetry;
        }
    }
    const auto due = [&](std::optional<Clock::time_point>& when) {
        if (when && now >= *when)
            return true;
        if (when && (!again || *when < *again))
            again = when;
        return false;
    };
    if (due(m_lingerUntil))
        stopLingering();
    const bool waiting = m_moved || std::abs(m_dx) >= 1 || std::abs(m_dy) >= 1;
    if (waiting) {
        if (now - m_lastSent < kSendInterval)
            return m_lastSent + kSendInterval;
        sendMovement();
        m_lastSent = now;
        if (m_active && !relative() && m_link->route() == InputLink::Route::Nvst)
            m_restAt = now + kRest;
    }
    if (due(m_restAt))
        sendPosition(true);
    return again;
}

void InputCore::update()
{
    const bool active = m_rig && m_rig->ready() && m_focused && !m_menuOpen && !m_picture.isEmpty() && !m_stream.isEmpty();
    if (!active)
        m_lingerUntil.reset();
    if (active != m_active) {
        if (!active)
            releaseHeld();
        m_active = active;
        m_pointerDirty = true;
        m_backend.grabKeyboard(active && m_grab);
        m_backend.hurry(active);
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
    sayWhetherLocked();
    if (m_pointerDirty) {
        m_pointerDirty = false;
        showPointer();
    }
}

void InputCore::holdPointer(Clock::time_point until, bool moving)
{
    m_lingerUntil = until;
    m_lookFrom = moving ? m_at : std::nullopt;
}

void InputCore::stopLingering()
{
    if (!std::exchange(m_lingerUntil, std::nullopt))
        return;
    m_pointerDirty = true;
    update();
}

void InputCore::sayWhetherLocked()
{
    const bool locked = relative() && !m_lingerUntil;
    if (std::exchange(m_saidLocked, locked) != locked)
        m_events.relativeChanged(locked);
}

void InputCore::showPointer()
{
    if (m_lingerUntil)
        return;
    const Shown before = m_shown;
    if (!m_active)
        m_shown = Shown::Toolkit;
    else if (relative())
        m_shown = Shown::Locked;
    else if (m_drawnInVideo)
        m_shown = Shown::Hidden;
    else if (m_steered)
        m_shown = Shown::Steered;
    else
        m_shown = m_cursor.image() ? Shown::Image : Shown::Shape;

    const auto reappearance = m_cursor.takeReappearance();
    if (before == Shown::Locked && m_shown != Shown::Locked) {
        std::optional<QPointF> at;
        if (reappearance && m_active) {
            at = QPointF(m_picture.x() + reappearance->x() * m_picture.width(),
                         m_picture.y() + reappearance->y() * m_picture.height());
            m_at = at;
            m_moved = false; // the rig is there already
        }
        m_backend.unlock(at);
    }
    switch (m_shown) {
    case Shown::Nothing: break;
    case Shown::Toolkit:
        if (before != m_shown)
            m_backend.release();
        break;
    case Shown::Hidden:
    case Shown::Steered: m_backend.hide(); break;
    case Shown::Locked:
        m_backend.hide();
        if (before != m_shown) {
            m_lockedAt = m_clock();
            m_looked = 0;
            m_backend.lock();
        }
        break;
    case Shown::Shape: m_backend.showShape(m_cursor.shape()); break;
    case Shown::Image:
        if (m_cursor.visible())
            m_backend.showImage(fitToScreen(*m_cursor.image(), m_ratio), m_ratio);
        else
            m_backend.hide();
        break;
    }
    if (before == Shown::Steered || m_shown == Shown::Steered)
        saySteered();
}

void InputCore::releaseHeld()
{
    if (m_rig) {
        for (const auto vk : m_keys) {
            m_modifiers &= ~modifierOf(vk);
            send({.key = vk, .modifiers = m_modifiers});
        }
        for (const auto button : m_buttons)
            send({.button = button});
    }
    m_keys.clear();
    m_buttons.clear();
    m_modifiers = 0;
    m_moved = false;
    m_dragFrom.reset();
    m_dropped.reset();
    m_pressed.reset();
    m_clicked.reset();
    m_restAt.reset();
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
    if (ordered)
        m_restAt.reset();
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
