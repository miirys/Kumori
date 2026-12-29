#include "pads/PadSender.h"

#include "stream/RemoteInput.h"

#include <utility>

namespace kumori {

void PadSender::setLink(std::shared_ptr<InputLink> link)
{
    m_link = std::move(link);
    m_bitmap = 0;
    m_sequence = {};
    m_held = {};
}

// Where one is lost, the sticks must not wait until it was sent again: the next report says all of it
// anew, and the rig leaves out what comes late by its number. A press and its release do keep their
// turn, and so does what follows them closely. Were the press the one that is late, a stick's report
// from after the release would get there first, and there would be nothing left of a quick tap.
InputLink::Lane PadSender::laneFor(int slot, const PadState& s, std::uint64_t now)
{
    constexpr int pulled = 30;                 // what games take for a trigger that is pressed
    constexpr std::uint64_t sentAgain = 150'000; // microseconds until a lost one has arrived after all
    auto& held = m_held[std::size_t(slot & 3)];
    const std::uint32_t pressed = s.buttons | std::uint32_t(s.lt > pulled) << 16 | std::uint32_t(s.rt > pulled) << 17;
    if (std::exchange(held.pressed, pressed) != pressed) held.until = now + sentAgain;
    return now < held.until ? InputLink::Lane::Steps : InputLink::Lane::Unordered;
}

void PadSender::put(int slot, std::uint16_t bitmap, const PadState& s, bool ordered)
{
    const auto now = m_link->clockMicros();
    const Bytes r = ri::padRecord(slot, bitmap, s.buttons, s.lt, s.rt, s.lx, s.ly, s.rx, s.ry, now);
    if (m_link->route() == InputLink::Route::Nvst) {
        m_link->sendCommand(laneFor(slot, s, now), ri::PadEvent, ri::numbered(r, now, slot, ++m_sequence[slot & 3]));
        return;
    }
    if (m_link->protocolVersion() <= 2) {
        m_link->send(ordered ? InputLink::Lane::Ordered : InputLink::Lane::Unordered, r);
        return;
    }
    if (ordered) m_link->send(InputLink::Lane::Ordered, ri::lone(r, now));
    else if (!m_link->send(InputLink::Lane::Unordered, ri::numbered(r, now, slot, ++m_sequence[slot & 3])))
        m_link->send(InputLink::Lane::Ordered, ri::sized(r, now));
}

void PadSender::announce(std::uint16_t bitmap, int first)
{
    const auto now = m_link->clockMicros();
    const Bytes r = ri::padRecord(first, bitmap, 0, 0, 0, 0, 0, 0, 0, m_link->route() == InputLink::Route::Nvst ? 0 : now);
    if (m_link->route() == InputLink::Route::Nvst) m_link->sendCommand(InputLink::Lane::Ordered, ri::PadEvent, ri::lone(r, now));
    else m_link->send(InputLink::Lane::Ordered, m_link->protocolVersion() <= 2 ? r : ri::lone(r, now));
    m_bitmap = bitmap;
}

void PadSender::state(int slot, unsigned connected, const PadState& s)
{
    if (!ready()) return;
    const std::uint16_t now = padBitmap(connected);
    if (now != m_bitmap) {
        for (int i = 0; i < 4; ++i) {
            if ((m_bitmap & ~now) & (1 << i)) put(i, m_bitmap, {}, true);
        }
        announce(now, connected ? std::countr_zero(connected & 0x0f) : 0);
    }
    if (connected & (1u << (slot & 3))) put(slot, now, s, false);
}

void PadSender::leave()
{
    if (ready() && m_bitmap) state(0, 0, {});
}

} // namespace kumori
