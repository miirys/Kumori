#pragma once

#include "stream/InputLink.h"

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace kumori {

// Mouse buttons as the rig numbers them.
enum class MouseButton : std::uint8_t { Left = 1, Middle = 2, Right = 3, Back = 4, Forward = 5 };

// Modifier bits a key record carries.
enum Modifier : std::uint16_t { ModShift = 1, ModCtrl = 2, ModAlt = 4, ModMeta = 8 };

// Lock state bits. The high three say which of the low three count.
enum LockKey : std::uint8_t { LockCaps = 0x01, LockNum = 0x02, LockScroll = 0x04, LocksKnown = 0x70 };

// Writes GeForce NOW's mouse and keyboard records and sends them, framed for the route in use.
// Records are the same on both routes: a little endian type, then big endian fields.
class InputRecords {
public:
    explicit InputRecords(std::shared_ptr<InputLink> link) : m_link(std::move(link)) {}

    // The rig has said hello and reads input.
    bool ready() const { return m_link->protocolVersion() > 0; }

    // The pointer is at x, y on a picture of width by height. `ordered` for the position a click
    // lands on, which must not arrive after the click.
    bool moveTo(std::uint16_t x, std::uint16_t y, std::uint16_t width, std::uint16_t height, bool ordered);
    bool moveBy(std::int16_t dx, std::int16_t dy);
    bool button(MouseButton button, bool down);
    // 120 per notch, positive away from the player.
    bool wheel(std::int16_t delta);
    // `vk` is the Windows key code of the key's place on a US keyboard. The rig is told the
    // player's layout separately and works out the letter.
    bool key(std::uint16_t vk, std::uint16_t modifiers, bool down);
    bool locks(std::uint8_t state);
    bool text(std::string_view utf8);

    // NVST only: whether the rig draws its pointer into the video.
    bool drawPointerInVideo(bool on);

    const std::shared_ptr<InputLink>& link() const { return m_link; }

private:
    enum class Framing { Lone, Sized };
    bool put(std::vector<std::uint8_t> record, Framing framing, InputLink::Lane lane);

    std::shared_ptr<InputLink> m_link;
};

} // namespace kumori
