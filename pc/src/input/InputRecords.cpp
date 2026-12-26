#include "input/InputRecords.h"

#include <algorithm>

namespace kumori {

namespace {

enum Type : std::uint32_t {
    KeyDown = 3,
    KeyUp = 4,
    MoveTo = 5,
    MoveBy = 7,
    ButtonDown = 8,
    ButtonUp = 9,
    Wheel = 10,
    Envelope = 14,
    Locks = 19,
    Text = 23,
};

constexpr std::uint16_t kRemoteInput = 0x0206;
constexpr std::uint16_t kPointerInVideo = 0x0308;
constexpr std::size_t kMostText = 960;

using Bytes = std::vector<std::uint8_t>;

void little32(Bytes& b, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        b.push_back(std::uint8_t(v >> (8 * i)));
}

void little64(Bytes& b, std::uint64_t v)
{
    for (int i = 0; i < 8; ++i)
        b.push_back(std::uint8_t(v >> (8 * i)));
}

void big(Bytes& b, std::uint64_t v, int width)
{
    for (int i = width - 1; i >= 0; --i)
        b.push_back(std::uint8_t(v >> (8 * i)));
}

Bytes record(Type type)
{
    Bytes b;
    b.reserve(64);
    little32(b, type);
    return b;
}

// The two routes agree on the fields up to here and differ behind them: WebRTC records close with
// zeros and a timestamp, NVST ones are padded and stamped by their envelope.
void closeForWebRtc(Bytes& b, std::size_t zeros, std::uint64_t micros)
{
    b.insert(b.end(), zeros, 0);
    big(b, micros, 8);
}

} // namespace

bool InputRecords::moveTo(std::uint16_t x, std::uint16_t y, std::uint16_t width, std::uint16_t height, bool ordered)
{
    const bool nvst = m_link->route() == InputLink::Route::Nvst;
    Bytes b = record(MoveTo);
    big(b, x, 2);
    big(b, y, 2);
    big(b, nvst ? 0x0800 : 0, 2); // "this is a position"; the web client leaves it at zero
    big(b, width, 2);
    big(b, height, 2);
    if (!nvst)
        closeForWebRtc(b, 4, m_link->clockMicros());
    return put(std::move(b), Framing::Sized, ordered ? InputLink::Lane::Ordered : InputLink::Lane::Unordered);
}

bool InputRecords::moveBy(std::int16_t dx, std::int16_t dy)
{
    Bytes b = record(MoveBy);
    big(b, std::uint16_t(dx), 2);
    big(b, std::uint16_t(dy), 2);
    big(b, 0, 2);
    if (m_link->route() == InputLink::Route::WebRtc)
        closeForWebRtc(b, 4, m_link->clockMicros());
    return put(std::move(b), Framing::Sized, InputLink::Lane::Unordered);
}

bool InputRecords::button(MouseButton button, bool down)
{
    Bytes b = record(down ? ButtonDown : ButtonUp);
    b.push_back(std::uint8_t(button));
    b.push_back(0);
    if (m_link->route() == InputLink::Route::WebRtc)
        closeForWebRtc(b, 4, m_link->clockMicros());
    return put(std::move(b), Framing::Lone, InputLink::Lane::Ordered);
}

bool InputRecords::wheel(std::int16_t delta)
{
    Bytes b = record(Wheel);
    big(b, 0, 2);
    big(b, std::uint16_t(delta), 2);
    big(b, 0, 2);
    if (m_link->route() == InputLink::Route::WebRtc)
        closeForWebRtc(b, 4, m_link->clockMicros());
    return put(std::move(b), Framing::Lone, InputLink::Lane::Ordered);
}

bool InputRecords::key(std::uint16_t vk, std::uint16_t modifiers, bool down)
{
    Bytes b = record(down ? KeyDown : KeyUp);
    big(b, vk, 2);
    big(b, modifiers, 2);
    if (m_link->route() == InputLink::Route::WebRtc)
        closeForWebRtc(b, 2, m_link->clockMicros());
    else
        b.insert(b.end(), 10, 0);
    return put(std::move(b), Framing::Lone, InputLink::Lane::Ordered);
}

bool InputRecords::locks(std::uint8_t state)
{
    Bytes b = record(Locks);
    b.push_back(state);
    return put(std::move(b), Framing::Lone, InputLink::Lane::Ordered);
}

bool InputRecords::text(std::string_view utf8)
{
    while (!utf8.empty()) {
        std::size_t n = std::min(utf8.size(), kMostText);
        while (n < utf8.size() && n > 0 && (std::uint8_t(utf8[n]) & 0xc0) == 0x80)
            --n;
        if (n == 0)
            return false; // not UTF-8
        Bytes b;
        b.reserve(n + 5);
        const bool webRtc = m_link->route() == InputLink::Route::WebRtc;
        if (webRtc)
            b.push_back(0x22); // text goes out without the outer timestamp
        little32(b, Text);
        b.insert(b.end(), utf8.begin(), utf8.begin() + std::ptrdiff_t(n));
        if (!(webRtc ? m_link->send(InputLink::Lane::Ordered, b) : put(std::move(b), Framing::Lone, InputLink::Lane::Ordered)))
            return false;
        utf8.remove_prefix(n);
    }
    return true;
}

bool InputRecords::drawPointerInVideo(bool on)
{
    if (m_link->route() != InputLink::Route::Nvst)
        return false;
    // 3 is what a stream starts with, so the rig goes on telling of its pointer. After a 1 it did not.
    const std::uint8_t value = on ? 3 : 0;
    return m_link->sendCommand(InputLink::Lane::Ordered, kPointerInVideo, {&value, 1});
}

bool InputRecords::put(Bytes b, Framing framing, InputLink::Lane lane)
{
    if (m_link->route() == InputLink::Route::WebRtc) {
        // GeForce NOW's web client keeps mouse movement on the ordered channel too.
        if (m_link->protocolVersion() <= 2)
            return m_link->send(InputLink::Lane::Ordered, b);
        Bytes out;
        out.reserve(b.size() + 12);
        out.push_back(0x23);
        big(out, m_link->clockMicros(), 8);
        if (framing == Framing::Lone) {
            out.push_back(0x22);
        } else {
            out.push_back(0x21);
            big(out, b.size(), 2);
        }
        out.insert(out.end(), b.begin(), b.end());
        return m_link->send(InputLink::Lane::Ordered, out);
    }

    // [length][type][body], padded to whole 8 byte slots with one to spare, stamped, and the whole
    // of that wrapped the same way again.
    Bytes inner;
    inner.reserve(b.size() + 32);
    big(inner, b.size(), 4);
    inner.insert(inner.end(), b.begin(), b.end());
    inner.resize((inner.size() + 8) / 8 * 8 + 8, 0);
    little64(inner, m_link->clockMicros());
    Bytes out;
    out.reserve(inner.size() + 8);
    big(out, inner.size() + 4, 4);
    little32(out, Envelope);
    out.insert(out.end(), inner.begin(), inner.end());
    return m_link->sendCommand(lane, kRemoteInput, out);
}

} // namespace kumori
