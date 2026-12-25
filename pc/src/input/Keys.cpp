#include "input/Keys.h"

#include "input/InputRecords.h"
#include "input/PlaceCodes.h"

#include <algorithm>
#include <array>

namespace kumori {

namespace {

struct Place {
    std::uint16_t code;
    std::uint8_t vk;
};

constexpr Place kPlaces[] = {
    {KEY_ESC, 0x1b}, {KEY_1, '1'}, {KEY_2, '2'}, {KEY_3, '3'}, {KEY_4, '4'}, {KEY_5, '5'}, {KEY_6, '6'},
    {KEY_7, '7'}, {KEY_8, '8'}, {KEY_9, '9'}, {KEY_0, '0'}, {KEY_MINUS, 0xbd}, {KEY_EQUAL, 0xbb},
    {KEY_BACKSPACE, 0x08}, {KEY_TAB, 0x09}, {KEY_Q, 'Q'}, {KEY_W, 'W'}, {KEY_E, 'E'}, {KEY_R, 'R'},
    {KEY_T, 'T'}, {KEY_Y, 'Y'}, {KEY_U, 'U'}, {KEY_I, 'I'}, {KEY_O, 'O'}, {KEY_P, 'P'}, {KEY_LEFTBRACE, 0xdb},
    {KEY_RIGHTBRACE, 0xdd}, {KEY_ENTER, 0x0d}, {KEY_LEFTCTRL, 0xa2}, {KEY_A, 'A'}, {KEY_S, 'S'}, {KEY_D, 'D'},
    {KEY_F, 'F'}, {KEY_G, 'G'}, {KEY_H, 'H'}, {KEY_J, 'J'}, {KEY_K, 'K'}, {KEY_L, 'L'}, {KEY_SEMICOLON, 0xba},
    {KEY_APOSTROPHE, 0xde}, {KEY_GRAVE, 0xc0}, {KEY_LEFTSHIFT, 0xa0}, {KEY_BACKSLASH, 0xdc}, {KEY_Z, 'Z'},
    {KEY_X, 'X'}, {KEY_C, 'C'}, {KEY_V, 'V'}, {KEY_B, 'B'}, {KEY_N, 'N'}, {KEY_M, 'M'}, {KEY_COMMA, 0xbc},
    {KEY_DOT, 0xbe}, {KEY_SLASH, 0xbf}, {KEY_RIGHTSHIFT, 0xa1}, {KEY_KPASTERISK, 0x6a}, {KEY_LEFTALT, 0xa4},
    {KEY_SPACE, 0x20}, {KEY_CAPSLOCK, 0x14}, {KEY_F1, 0x70}, {KEY_F2, 0x71}, {KEY_F3, 0x72}, {KEY_F4, 0x73},
    {KEY_F5, 0x74}, {KEY_F6, 0x75}, {KEY_F7, 0x76}, {KEY_F8, 0x77}, {KEY_F9, 0x78}, {KEY_F10, 0x79},
    {KEY_NUMLOCK, 0x90}, {KEY_SCROLLLOCK, 0x91}, {KEY_KP7, 0x67}, {KEY_KP8, 0x68}, {KEY_KP9, 0x69},
    {KEY_KPMINUS, 0x6d}, {KEY_KP4, 0x64}, {KEY_KP5, 0x65}, {KEY_KP6, 0x66}, {KEY_KPPLUS, 0x6b}, {KEY_KP1, 0x61},
    {KEY_KP2, 0x62}, {KEY_KP3, 0x63}, {KEY_KP0, 0x60}, {KEY_KPDOT, 0x6e}, {KEY_102ND, 0xe2}, {KEY_F11, 0x7a},
    {KEY_F12, 0x7b}, {KEY_RO, 0xc2}, {KEY_HENKAN, 0xea}, {KEY_KATAKANAHIRAGANA, 0xe9}, {KEY_MUHENKAN, 0xeb},
    {KEY_KPENTER, 0x0d}, {KEY_RIGHTCTRL, 0xa3}, {KEY_KPSLASH, 0x6f}, {KEY_SYSRQ, 0x2a}, {KEY_RIGHTALT, 0xa5},
    {KEY_HOME, 0x24}, {KEY_UP, 0x26}, {KEY_PAGEUP, 0x21}, {KEY_LEFT, 0x25}, {KEY_RIGHT, 0x27}, {KEY_END, 0x23},
    {KEY_DOWN, 0x28}, {KEY_PAGEDOWN, 0x22}, {KEY_INSERT, 0x2d}, {KEY_DELETE, 0x2e}, {KEY_KPEQUAL, 0xbb},
    {KEY_PAUSE, 0x13}, {KEY_KPCOMMA, 0xbc}, {KEY_HANGEUL, 0x15}, {KEY_HANJA, 0x19}, {KEY_YEN, 0xc1},
    {KEY_LEFTMETA, 0x5b}, {KEY_RIGHTMETA, 0x5c}, {KEY_COMPOSE, 0x5d}, {KEY_F13, 0x7c}, {KEY_F14, 0x7d},
    {KEY_F15, 0x7e}, {KEY_F16, 0x7f}, {KEY_F17, 0x80}, {KEY_F18, 0x81}, {KEY_F19, 0x82}, {KEY_F20, 0x83},
    {KEY_F21, 0x84}, {KEY_F22, 0x85}, {KEY_F23, 0x86}, {KEY_F24, 0x87},
};

constexpr auto kByCode = [] {
    std::array<std::uint8_t, 256> table{};
    for (const Place& p : kPlaces)
        table[p.code] = p.vk;
    return table;
}();

} // namespace

std::uint16_t keyFromLinux(std::uint32_t code) { return code < kByCode.size() ? kByCode[code] : 0; }

// Up to F12 Linux numbers keys by the codes the first PC keyboards sent, which are the ones Windows
// still reports.
std::uint32_t linuxFromScan(std::uint8_t scan, bool extended)
{
    if (!extended) {
        switch (scan) {
        case 0x54: return KEY_SYSRQ; // Print Screen with Alt held
        case 0x59: return KEY_KPEQUAL;
        case 0x70: return KEY_KATAKANAHIRAGANA;
        case 0x71: return KEY_HANJA;
        case 0x72: return KEY_HANGEUL;
        case 0x73: return KEY_RO;
        case 0x76: return KEY_F24;
        case 0x79: return KEY_HENKAN;
        case 0x7b: return KEY_MUHENKAN;
        case 0x7d: return KEY_YEN;
        case 0x7e: return KEY_KPCOMMA;
        case 0xf1: return KEY_HANJA;
        case 0xf2: return KEY_HANGEUL;
        }
        if (scan >= 0x64 && scan <= 0x6e)
            return KEY_F13 + (scan - 0x64);
        return scan <= KEY_F12 ? scan : 0;
    }
    switch (scan) {
    case 0x10: return KEY_PREVIOUSSONG;
    case 0x19: return KEY_NEXTSONG;
    case 0x1c: return KEY_KPENTER;
    case 0x1d: return KEY_RIGHTCTRL;
    case 0x20: return KEY_MUTE;
    case 0x22: return KEY_PLAYPAUSE;
    case 0x24: return KEY_STOPCD;
    case 0x2e: return KEY_VOLUMEDOWN;
    case 0x30: return KEY_VOLUMEUP;
    case 0x35: return KEY_KPSLASH;
    case 0x37: return KEY_SYSRQ;
    case 0x38: return KEY_RIGHTALT;
    case 0x45: return KEY_NUMLOCK;
    case 0x46: return KEY_PAUSE; // with Ctrl held
    case 0x47: return KEY_HOME;
    case 0x48: return KEY_UP;
    case 0x49: return KEY_PAGEUP;
    case 0x4b: return KEY_LEFT;
    case 0x4d: return KEY_RIGHT;
    case 0x4f: return KEY_END;
    case 0x50: return KEY_DOWN;
    case 0x51: return KEY_PAGEDOWN;
    case 0x52: return KEY_INSERT;
    case 0x53: return KEY_DELETE;
    case 0x5b: return KEY_LEFTMETA;
    case 0x5c: return KEY_RIGHTMETA;
    case 0x5d: return KEY_COMPOSE;
    default: return 0;
    }
}

std::uint16_t modifierOf(std::uint16_t vk)
{
    switch (vk) {
    case 0xa0:
    case 0xa1: return ModShift;
    case 0xa2:
    case 0xa3: return ModCtrl;
    case 0xa4:
    case 0xa5: return ModAlt;
    case 0x5b:
    case 0x5c: return ModMeta;
    default: return 0;
    }
}

bool isLockKey(std::uint16_t vk) { return vk == 0x14 || vk == 0x90 || vk == 0x91; }

const std::vector<StreamShortcut>& defaultStreamShortcuts()
{
    static const std::vector<StreamShortcut> table{
        {StreamAction::Menu, ModCtrl, 'G'},
        {StreamAction::Stats, ModCtrl, 'N'},
        {StreamAction::Microphone, ModCtrl, 'M'},
        {StreamAction::Paste, ModCtrl, 'V'},
        {StreamAction::EndGame, ModAlt, 0x73},
        {StreamAction::Fullscreen, 0, 0x7a},
    };
    return table;
}

std::optional<StreamAction> findShortcut(const std::vector<StreamShortcut>& shortcuts, std::uint16_t modifiers,
                                         std::uint16_t vk)
{
    const auto hit = std::ranges::find_if(
        shortcuts, [&](const StreamShortcut& s) { return s.vk == vk && s.modifiers == modifiers; });
    return hit == shortcuts.end() ? std::nullopt : std::optional(hit->action);
}

} // namespace kumori
