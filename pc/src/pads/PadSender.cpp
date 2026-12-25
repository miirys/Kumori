#include "pads/PadSender.h"

#include "stream/RemoteInput.h"

namespace kumori {

void PadSender::setLink(std::shared_ptr<InputLink> link)
{
    m_link = std::move(link);
    m_bitmap = 0;
    m_sequence = {};
}

void PadSender::put(int slot, std::uint16_t bitmap, const PadState& s, bool ordered)
{
    const auto now = m_link->clockMicros();
    const Bytes r = ri::padRecord(slot, bitmap, s.buttons, s.lt, s.rt, s.lx, s.ly, s.rx, s.ry, now);
    if (m_link->route() == InputLink::Route::Nvst) {
        m_link->sendCommand(InputLink::Lane::Unordered, ri::PadEvent, ri::numbered(r, now, slot, ++m_sequence[slot & 3]));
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

void PadSender::record(std::uint32_t type, std::span<const std::uint8_t> body, bool sized)
{
    const auto now = m_link->clockMicros();
    if (m_link->route() == InputLink::Route::Nvst) {
        m_link->sendCommand(InputLink::Lane::Ordered, ri::RemoteInput, ri::enveloped(type, body, now));
        return;
    }
    Writer w;
    w.le(type).bytes(body).zeros(4).be(now);
    if (m_link->protocolVersion() <= 2) m_link->send(InputLink::Lane::Ordered, w);
    else m_link->send(InputLink::Lane::Ordered, sized ? ri::sized(w, now) : ri::lone(w, now));
}

void PadSender::mouse(const PadPointer::Step& s)
{
    if (!ready()) return;
    if (s.dx || s.dy) {
        const auto clip = [](int v) { return std::int16_t(std::clamp(v, -32768, 32767)); };
        record(7, Writer().be(clip(s.dx)).be(clip(s.dy)).zeros(2), true);
    }
    if (s.wheel) record(10, Writer().zeros(2).be(std::int16_t(s.wheel)).zeros(2), false);
    constexpr std::pair<std::uint16_t, std::uint8_t> buttons[] = {{pad::A, 1}, {pad::X, 2}, {pad::B, 3}};
    for (const auto& [bit, button] : buttons) {
        if (s.pressed & bit) record(8, Writer().u8(button).zeros(1), false);
        if (s.released & bit) record(9, Writer().u8(button).zeros(1), false);
    }
}

} // namespace kumori
