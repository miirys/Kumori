#pragma once

#include "pads/PadLogic.h"
#include "stream/InputLink.h"

#include <memory>

namespace kumori {

// Puts controller state on the wire. A rig reads a pad only after it has been registered, on the
// ordered lane, with a bitmap of every pad connected; a pad that leaves is first let go under the
// bitmap that still lists it, so a held button cannot stick.
class PadSender {
public:
    void setLink(std::shared_ptr<InputLink> link);
    bool ready() const { return m_link && m_link->protocolVersion() > 0; }

    void state(int slot, unsigned connected, const PadState& s);
    // Everything let go and nothing connected.
    void leave();

private:
    void announce(std::uint16_t bitmap, int first);
    InputLink::Lane laneFor(int slot, const PadState& s, std::uint64_t now);
    void put(int slot, std::uint16_t bitmap, const PadState& s, bool ordered);

    std::shared_ptr<InputLink> m_link;
    std::uint16_t m_bitmap = 0;
    // Counts on for as long as the link lives: a pad that came back numbered from 1 again is
    // ignored as late.
    std::array<std::uint16_t, 4> m_sequence{};
    struct Held {
        std::uint32_t pressed = 0; // in the last report
        std::uint64_t until = 0;   // when its last change is sure to have arrived
    };
    std::array<Held, 4> m_held{};
};

} // namespace kumori
