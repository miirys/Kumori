#pragma once

#include "stream/Bytes.h"

namespace kumori {

struct RumbleEvent {
    int slot = 0;
    double low = 0, high = 0; // the heavy and the light motor, 0 to 1
    int ms = 1000;
};

// The records behind the rumble command 0x010b: a kind, a byte count and that many bytes, all
// little endian. Kind 1 is a pad and its two motors; kind 2 adds milliseconds. Taken only when
// every length in it adds up.
inline std::vector<RumbleEvent> readRumble(View payload)
{
    Reader r(payload);
    const auto kind = r.le<std::uint16_t>(), length = r.le<std::uint16_t>();
    const std::size_t size = kind == 1 ? 6 : 8;
    if (!r.ok() || (kind != 1 && kind != 2) || length != r.left() || length % size) return {};
    std::vector<RumbleEvent> out;
    while (r.left() >= size) {
        RumbleEvent e;
        e.slot = r.le<std::uint16_t>();
        e.low = r.le<std::uint16_t>() / 65535.0;
        e.high = r.le<std::uint16_t>() / 65535.0;
        if (kind == 2) if (const int ms = r.le<std::uint16_t>(); ms > 0) e.ms = ms;
        if (e.slot < 4) out.push_back(e);
    }
    return out;
}

} // namespace kumori
