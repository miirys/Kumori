#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

// The decisions behind controller input, apart from devices and the network so they can be tested.
namespace kumori {

namespace pad {
enum Button : std::uint16_t {
    Up = 0x0001, Down = 0x0002, Left = 0x0004, Right = 0x0008,
    Start = 0x0010, Back = 0x0020, LeftStick = 0x0040, RightStick = 0x0080,
    LeftBumper = 0x0100, RightBumper = 0x0200, Guide = 0x0400,
    A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000,
};
}

// One controller as the rig reads it: XInput's buttons, triggers 0 to 255, sticks with up positive.
struct PadState {
    std::uint16_t buttons = 0;
    std::uint8_t lt = 0, rt = 0;
    std::int16_t lx = 0, ly = 0, rx = 0, ry = 0;
    bool operator==(const PadState&) const = default;
};

// A resting stick is never quite centred, and the leftover tilt makes a camera creep. The two axes
// are judged together, so diagonals stay diagonal, and travel past the zone is stretched so full
// tilt still reaches the ends.
inline void applyDeadZone(std::int16_t& x, std::int16_t& y, double inner = 0.10)
{
    const double fx = x / 32767.0, fy = y / 32767.0, mag = std::hypot(fx, fy);
    if (mag <= inner) {
        x = y = 0;
        return;
    }
    const double k = (mag - inner) / (1 - inner) / mag;
    const auto axis = [](double v) { return std::int16_t(std::lround(std::clamp(v, -1.0, 1.0) * 32767)); };
    x = axis(fx * k);
    y = axis(fy * k);
}

// A short press of Start is the game's. Held for `Hold` it opens Kumori's menu, and the game never
// sees it.
class MenuGesture {
public:
    static constexpr std::int64_t Hold = 600, Pulse = 100; // ms

    void press(std::int64_t now, bool paused)
    {
        m_since = now;
        m_opened = false;
        m_mine = paused; // it belongs to the menu that is open, even if it closes it
    }
    // True once, when the press has lasted long enough.
    bool held(std::int64_t now)
    {
        if (!m_since || m_opened || m_mine || now - *m_since < Hold) return false;
        return m_opened = true;
    }
    void release(std::int64_t now, bool paused)
    {
        if (m_since && !m_opened && !m_mine && !paused) m_startUntil = now + Pulse;
        m_since.reset();
    }
    bool startDown(std::int64_t now) const { return now < m_startUntil; }

private:
    std::optional<std::int64_t> m_since;
    std::int64_t m_startUntil = 0;
    bool m_opened = false, m_mine = false;
};

// Buttons held when the game gets control back stay hidden from it until they are let go, so the
// press that chose Resume does not reach the game.
class HeldButtons {
public:
    void resume(std::uint16_t down) { m_hidden = down; }
    std::uint16_t apply(std::uint16_t buttons)
    {
        m_hidden &= buttons;
        return buttons & ~m_hidden;
    }

private:
    std::uint16_t m_hidden = 0;
};

// Tells a controller in use from one lying still, measured from where it last counted as used.
class ActivityGate {
public:
    bool moved(const PadState& s)
    {
        if (!m_rest) {
            m_rest = s;
            return false;
        }
        const auto far = [](int a, int b, int by) { return std::abs(a - b) > by; };
        const bool used = s.buttons != m_rest->buttons || far(s.lt, m_rest->lt, 20) || far(s.rt, m_rest->rt, 20)
            || far(s.lx, m_rest->lx, 4000) || far(s.ly, m_rest->ly, 4000) || far(s.rx, m_rest->rx, 4000) || far(s.ry, m_rest->ry, 4000);
        if (used) m_rest = s;
        return used;
    }

private:
    std::optional<PadState> m_rest;
};

// The small shakes of the menus. One after a rest is felt at once and in full. In a fast run they get
// lighter and keep a gap, and one that comes too soon is left out, never played late.
class MenuTicks {
public:
    enum Kind { Step, Page, Press, Back };
    struct Tick {
        double low = 0, high = 0;
        int ms = 0;
    };
    std::optional<Tick> play(Kind kind, std::int64_t now)
    {
        static constexpr Tick kinds[] = {{0, 0.22, 14}, {0.1, 0.32, 20}, {0.24, 0.3, 24}, {0.16, 0.14, 20}};
        const auto since = now - m_last;
        const bool light = kind == Step;
        if (since < (light ? 70 : 35)) return std::nullopt;
        m_run = since < 260 ? std::min(m_run + 1, 6) : 0;
        m_last = now;
        Tick t = kinds[kind];
        if (light) t.high *= 1 - 0.09 * m_run;
        return t;
    }

private:
    std::int64_t m_last = -10000;
    int m_run = 0;
};

// Both sticks clicked in together switch mouse mode. It fires once per press.
class Chord {
public:
    bool update(std::uint16_t buttons)
    {
        constexpr std::uint16_t both = pad::LeftStick | pad::RightStick;
        if ((buttons & both) == both) {
            if (!m_armed) return false;
            m_armed = false;
            return true;
        }
        if (!(buttons & both)) m_armed = true;
        return false;
    }

private:
    bool m_armed = true;
};

// The controller as a mouse, for launchers that only take a pointer. The left stick moves, the
// right one scrolls, A, B and X are the left, right and middle buttons.
class PadPointer {
public:
    struct Step {
        int dx = 0, dy = 0, wheel = 0;
        std::uint16_t pressed = 0, released = 0; // A, B and X
    };

    Step step(const PadState& s, double seconds, double speed)
    {
        seconds = std::clamp(seconds, 0.0, 0.1);
        m_x += shape(s.lx) * 1600 * speed * seconds;
        m_y -= shape(s.ly) * 1600 * speed * seconds;
        m_wheel += shape(s.ry) * 12 * 120 * speed * seconds;
        Step out = change(s.buttons & (pad::A | pad::B | pad::X));
        // Movement below one count carries over, so slow drags still move.
        out.dx = take(m_x);
        out.dy = take(m_y);
        out.wheel = take(m_wheel);
        return out;
    }
    Step release()
    {
        m_x = m_y = m_wheel = 0;
        return change(0);
    }

private:
    static double shape(int v)
    {
        const double f = std::clamp(v / 32767.0, -1.0, 1.0), a = std::abs(f);
        if (a <= 0.16) return 0;
        const double t = (a - 0.16) / 0.84;
        return std::copysign(t * t, f);
    }
    static int take(double& v)
    {
        const int whole = int(v);
        v -= whole;
        return whole;
    }
    Step change(std::uint16_t now)
    {
        Step out;
        out.pressed = now & ~m_down;
        out.released = m_down & ~now;
        m_down = now;
        return out;
    }
    double m_x = 0, m_y = 0, m_wheel = 0;
    std::uint16_t m_down = 0;
};

// The rig lists every pad twice: bit i says it is there, bit i + 8 that it is an Xbox style pad.
inline std::uint16_t padBitmap(unsigned connected) { return std::uint16_t((connected & 0x0f) | ((connected & 0x0f) << 8)); }

} // namespace kumori
