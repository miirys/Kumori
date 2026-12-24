#pragma once

#include "stream/Bytes.h"
#include "stream/InputLink.h"

// How remote input records are framed on each route. Both the controllers and the mouse and
// keyboard use these.
namespace kumori::ri {

enum Command : std::uint16_t {
    RemoteInput = 0x0206,
    PadEvent = 0x020d,
};

// The body of a pad record, after its type word. The numbers that never change are the record's
// own lengths and a fixed tag.
inline Bytes padRecord(int slot, std::uint16_t bitmap, std::uint16_t buttons, std::uint8_t lt, std::uint8_t rt,
                       std::int16_t lx, std::int16_t ly, std::int16_t rx, std::int16_t ry, std::uint64_t micros)
{
    Writer w(38);
    w.le(std::uint32_t(12)).le(std::uint16_t(26)).le(std::uint16_t(slot & 3)).le(bitmap).le(std::uint16_t(20)).le(buttons);
    w.u8(lt).u8(rt).le(lx).le(ly).le(rx).le(ry).le(std::uint16_t(0)).le(std::uint16_t(85)).le(std::uint16_t(0)).le(micros);
    return w.take();
}

// [0x23][microseconds, big endian][0x22][record]
inline Bytes lone(View record, std::uint64_t micros)
{
    Writer w(10 + record.size());
    w.u8(0x23).be(micros).u8(0x22).bytes(record);
    return w.take();
}

// [0x23][microseconds][0x21][length][record]
inline Bytes sized(View record, std::uint64_t micros)
{
    Writer w(12 + record.size());
    w.u8(0x23).be(micros).u8(0x21).be(std::uint16_t(record.size())).bytes(record);
    return w.take();
}

// The same with the pad's own counter, for the lane that drops late reports.
inline Bytes numbered(View record, std::uint64_t micros, int slot, std::uint16_t sequence)
{
    Writer w(16 + record.size());
    w.u8(0x23).be(micros).u8(0x26).u8(std::uint8_t(slot & 3)).be(sequence).u8(0x21).be(std::uint16_t(record.size())).bytes(record);
    return w.take();
}

// The native route: [length, big endian][type, little endian][body], inside an envelope of type
// 0x0e that is padded to whole 8 byte slots and ends in a little endian time.
inline Bytes enveloped(std::uint32_t type, View body, std::uint64_t micros)
{
    const std::size_t inner = 8 + body.size(), padded = (inner + 8) / 8 * 8 + 8;
    Writer w(8 + padded + 8);
    if (inner <= 0x7e * 8 - 1) w.be(std::uint32_t(4 + padded + 8)).le(std::uint32_t(0x0e));
    w.be(std::uint32_t(4 + body.size())).le(type).bytes(body);
    if (inner <= 0x7e * 8 - 1) w.zeros(padded - inner).le(micros);
    return w.take();
}

} // namespace kumori::ri
