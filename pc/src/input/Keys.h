#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace kumori {

// The Windows key code for a key's place on the keyboard, from its Linux key code. Places are
// named after a US keyboard, as GeForce NOW does, whatever is printed on the key. 0 when the key
// has no place on a Windows keyboard.
std::uint16_t keyFromLinux(std::uint32_t code);

// The Linux key code for a scan code as Windows reports it, or 0. `extended` is its E0 flag.
std::uint32_t linuxFromScan(std::uint8_t scan, bool extended);

// The modifier bit a key code holds down, or 0.
std::uint16_t modifierOf(std::uint16_t vk);

// Caps Lock, Num Lock and Scroll Lock. The rig is told their state, not their presses.
bool isLockKey(std::uint16_t vk);

enum class StreamAction {
    Menu,
    Stats,
    Fullscreen,
    Microphone,
    Paste,
    EndGame,
    KeyboardInput,
    Screenshot,
    PhotoMode,
    Record,
    SaveReplay,
    ToggleReplay,
};

struct StreamShortcut {
    StreamAction action;
    std::uint16_t modifiers;
    std::uint16_t vk;
};

// GeForce NOW's own shortcuts for what Kumori can do during a stream. It has none for full screen;
// F11 is ours. The rest of its table is left to the game until Kumori has the feature:
// Ctrl+K keyboard, Ctrl+1 screenshot, Ctrl+2 photo mode, Ctrl+9 record, Ctrl+0 save replay and
// Ctrl+Shift+0 replay on or off.
const std::vector<StreamShortcut>& defaultStreamShortcuts();

std::optional<StreamAction> findShortcut(const std::vector<StreamShortcut>& shortcuts, std::uint16_t modifiers,
                                         std::uint16_t vk);

} // namespace kumori
