#include "pads/Pads.h"

#include <SDL3/SDL.h>

#include <chrono>

namespace kumori {

using namespace Qt::StringLiterals;

static std::int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Pads::Pads(QObject* parent) : QObject(parent)
{
    m_thread = std::thread([this] { run(); });
}

Pads::~Pads()
{
    m_quit = true;
    m_thread.join();
}

void Pads::run()
{
    // Kumori draws its own window, so SDL is asked for controllers and nothing else.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        qWarning("controllers are unavailable: %s", SDL_GetError());
        return;
    }
    while (!m_quit) {
        bool changed = false;
        int wait;
        {
            std::scoped_lock hold(m_lock);
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                    open(e.gdevice.which);
                    changed = true;
                } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                    close(e.gdevice.which);
                    changed = true;
                } else if (e.type == SDL_EVENT_JOYSTICK_BATTERY_UPDATED) {
                    const auto it = m_devices.find(e.jbattery.which);
                    if (it != m_devices.end()) {
                        it->second.battery = e.jbattery.percent;
                        changed = true;
                    }
                }
            }
            const auto now = nowMs();
            for (auto& [id, d] : m_devices) {
                read(d);
                step(d, now);
            }
            // A thousand reads a second while a game has them, a display's worth for the interface,
            // and only a look for new ones when there are none.
            wait = m_devices.empty() ? 250 : m_playing ? 1 : 6;
        }
        if (changed) QMetaObject::invokeMethod(this, &Pads::publish, Qt::QueuedConnection);
        std::this_thread::sleep_for(std::chrono::milliseconds(wait));
    }
    std::scoped_lock hold(m_lock);
    for (auto& [id, d] : m_devices) {
        SDL_RumbleGamepad(d.pad, 0, 0, 0);
        SDL_CloseGamepad(d.pad);
    }
    m_devices.clear();
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

unsigned Pads::mask() const
{
    unsigned m = 0;
    for (const auto& [id, d] : m_devices) if (d.slot >= 0) m |= 1u << d.slot;
    return m;
}

void Pads::open(std::uint32_t id)
{
    if (m_devices.contains(id)) return;
    SDL_Gamepad* pad = SDL_OpenGamepad(id);
    if (!pad) return;
    Device d;
    d.pad = pad;
    d.name = QString::fromUtf8(SDL_GetGamepadName(pad));
    switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: d.kind = u"playstation"_s; break;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: d.kind = u"nintendo"_s; break;
    default: d.kind = u"xbox"_s;
    }
    d.battery = -1;
    int percent = -1;
    if (SDL_GetGamepadPowerInfo(pad, &percent) != SDL_POWERSTATE_ERROR) d.battery = percent;
    d.rumbles = SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
    // A pad keeps its number while it stays, and a new one takes the lowest free.
    const unsigned used = mask();
    for (int s = 0; s < 4 && d.slot < 0; ++s) if (!(used & (1u << s))) d.slot = s;
    if (d.slot >= 0 && m_playing) emit notice(u"%1 connected as player %2"_s.arg(d.name).arg(d.slot + 1));
    m_devices.emplace(id, std::move(d));
    m_slots = mask();
}

void Pads::close(std::uint32_t id)
{
    const auto it = m_devices.find(id);
    if (it == m_devices.end()) return;
    const int slot = it->second.slot;
    const QString name = it->second.name;
    SDL_RumbleGamepad(it->second.pad, 0, 0, 0);
    SDL_CloseGamepad(it->second.pad);
    m_devices.erase(it);
    m_slots = mask();
    if (slot < 0) return;
    if (slot == m_watched) {
        m_watched = -1;
        if (m_watch) emit stateChanged(slot, 0, 0, 0, 0, 0, 0, 0);
    }
    if (m_playing) {
        m_sender.state(slot, mask(), {});
        emit notice(u"%1 disconnected"_s.arg(name));
    }
    if (m_pointerOn && slot == m_pointerSlot) setPointer(false, false);
    // One that found all four places taken plays now.
    for (auto& [other, d] : m_devices) {
        if (d.slot >= 0) continue;
        d.slot = slot;
        m_slots = mask();
        break;
    }
}

void Pads::read(Device& d)
{
    static constexpr std::pair<SDL_GamepadButton, std::uint16_t> map[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, pad::Up}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, pad::Down},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, pad::Left}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, pad::Right},
        {SDL_GAMEPAD_BUTTON_START, pad::Start}, {SDL_GAMEPAD_BUTTON_BACK, pad::Back},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, pad::LeftStick}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, pad::RightStick},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, pad::LeftBumper}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, pad::RightBumper},
        {SDL_GAMEPAD_BUTTON_GUIDE, pad::Guide}, {SDL_GAMEPAD_BUTTON_SOUTH, pad::A}, {SDL_GAMEPAD_BUTTON_EAST, pad::B},
        {SDL_GAMEPAD_BUTTON_WEST, pad::X}, {SDL_GAMEPAD_BUTTON_NORTH, pad::Y},
    };
    PadState s;
    for (const auto& [button, bit] : map) if (SDL_GetGamepadButton(d.pad, button)) s.buttons |= bit;
    const auto axis = [&](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(d.pad, a); };
    s.lt = std::uint8_t(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) * 255 / 32767);
    s.rt = std::uint8_t(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) * 255 / 32767);
    // SDL's sticks point down for positive; the rig's point up.
    const auto up = [](std::int16_t v) { return std::int16_t(v == -32768 ? 32767 : -v); };
    s.lx = axis(SDL_GAMEPAD_AXIS_LEFTX);
    s.ly = up(axis(SDL_GAMEPAD_AXIS_LEFTY));
    s.rx = axis(SDL_GAMEPAD_AXIS_RIGHTX);
    s.ry = up(axis(SDL_GAMEPAD_AXIS_RIGHTY));
    applyDeadZone(s.lx, s.ly, m_deadZone);
    applyDeadZone(s.rx, s.ry, m_deadZone);
    d.raw = s;
}

void Pads::step(Device& d, std::int64_t now)
{
    PadState s = d.raw;
    const bool moved = d.gate.moved(s);
    if (moved) {
        if (!m_leadingSeen.exchange(true)) QMetaObject::invokeMethod(this, [this] { setLeading(true); }, Qt::QueuedConnection);
        if (m_playing) emit activity();
    }
    if (d.slot >= 0 && (moved || m_watched < 0)) m_watched = d.slot;
    if (m_watch && m_watched >= 0 && d.slot == m_watched) emit stateChanged(d.slot, s.buttons, s.lx / 32767.0, s.ly / 32767.0, s.rx / 32767.0, s.ry / 32767.0, s.lt / 255.0, s.rt / 255.0);
    if (!m_playing) {
        steer(d, now);
        return;
    }
    const bool start = s.buttons & pad::Start;
    const bool was = d.sent.buttons & 0x0800; // the raw Start of the last read, kept in an unused bit
    if (start && !was) d.menu.press(now, m_paused);
    if (!start && was) d.menu.release(now, m_paused);
    if (start && d.menu.held(now)) emit menuAsked();
    s.buttons &= ~pad::Start;
    if (d.menu.startDown(now)) s.buttons |= pad::Start;

    if (m_paused) {
        steer(d, now);
        s = {};
    } else if (d.chord.update(s.buttons)) {
        d.held.resume(s.buttons);
        // Whichever controller asks for it has it.
        m_pointerSlot = d.slot;
        setPointer(!m_pointerOn, true);
        s = {};
    } else {
        s.buttons = d.held.apply(s.buttons);
    }
    if (m_pointerOn && !m_paused && d.slot == m_pointerSlot) {
        const double dt = (now - m_pointerAt) / 1000.0;
        if (dt >= 0.004) {
            m_pointerAt = now;
            move(m_pointer.step(s, dt, m_pointerSpeed));
        }
        s = {};
    }
    const std::uint16_t mark = start ? 0x0800 : 0;
    PadState before = d.sent;
    before.buttons &= ~0x0800;
    // A pad at rest says nothing, so its state is repeated now and then: the lane it travels on
    // may drop the last report.
    if (d.slot >= 0 && (!(s == before) || now - d.sentAt >= 100)) {
        m_sender.state(d.slot, mask(), s);
        d.sentAt = now;
    }
    d.sent = s;
    d.sent.buttons |= mark;
}

// Kumori's own screens: the pad and the left stick move the focus, held ones repeat.
void Pads::steer(Device& d, std::int64_t now)
{
    std::uint16_t b = d.raw.buttons;
    constexpr int far = 18000, near = 11000;
    const auto stick = [&](int v, std::uint16_t bit) { if (v > (d.navDown & bit ? near : far)) b |= bit; };
    // A stick held diagonally must not start a fresh press with every little wobble.
    const int x = std::abs(d.raw.lx), y = std::abs(d.raw.ly);
    const int margin = d.navDown & (pad::Left | pad::Right) ? -3000 : d.navDown & (pad::Up | pad::Down) ? 3000 : 0;
    if (x > y + margin) {
        stick(d.raw.lx, pad::Right);
        stick(-d.raw.lx, pad::Left);
    } else {
        stick(d.raw.ly, pad::Up);
        stick(-d.raw.ly, pad::Down);
    }
    static constexpr std::pair<std::uint16_t, int> keys[] = {
        {pad::Up, Qt::Key_Up}, {pad::Down, Qt::Key_Down}, {pad::Left, Qt::Key_Left}, {pad::Right, Qt::Key_Right},
        {pad::A, Qt::Key_Return}, {pad::B, Qt::Key_Escape}, {pad::Y, Qt::Key_Slash}, {pad::X, Qt::Key_Menu},
        {pad::LeftBumper, Qt::Key_PageUp}, {pad::RightBumper, Qt::Key_PageDown},
    };
    constexpr std::uint16_t arrows = pad::Up | pad::Down | pad::Left | pad::Right;
    const std::uint16_t fresh = b & ~d.navDown, gone = d.navDown & ~b;
    for (const auto& [bit, key] : keys) {
        if (fresh & bit) emit navigate(key, true, false);
        if (gone & bit) emit navigate(key, false, false);
    }
    if (fresh & arrows) d.navNext = now + 380;
    else if ((b & arrows) && now >= d.navNext) {
        d.navNext = now + 90;
        for (const auto& [bit, key] : keys) if (b & bit & arrows) emit navigate(key, true, true);
    }
    d.navDown = b;
    d.scrolling = std::abs(d.raw.ry) > (d.scrolling ? 4000 : 6000);
    if (d.scrolling) emit scrolled(-d.raw.ry / 32767.0);
}

void Pads::setPointer(bool on, bool say)
{
    if (on == m_pointerOn) return;
    m_pointerOn = on;
    m_pointerAt = nowMs();
    if (!on) move(m_pointer.release());
    emit pointerChanged(on);
    if (say) emit notice(on ? u"Mouse mode is on: move with the left stick, click with A, and click both sticks to go back"_s : u"Mouse mode is off"_s);
}

void Pads::move(const PadPointer::Step& s)
{
    if (s.dx || s.dy || s.wheel || s.pressed || s.released) emit steered(s);
}

void Pads::setPointerOn(bool on)
{
    std::scoped_lock hold(m_lock);
    if (!m_playing || !mask()) return;
    m_pointerSlot = m_watched >= 0 && (mask() & (1u << m_watched)) ? m_watched : std::countr_zero(mask());
    setPointer(on, false);
}

void Pads::play(std::shared_ptr<InputLink> link, bool paused)
{
    std::scoped_lock hold(m_lock);
    m_sender.setLink(std::move(link));
    m_playing = true;
    m_paused = paused;
    const auto now = nowMs();
    for (auto& [id, d] : m_devices) {
        // The A that pressed Play is not the game's.
        d.held.resume(d.raw.buttons);
        d.menu = {};
        d.sent = {};
        d.sentAt = 0;
        if (!paused) d.navDown = 0;
        if (d.raw.buttons & pad::Start) {
            d.menu.press(now, true);
            d.sent.buttons = 0x0800;
        }
    }
}

void Pads::stop()
{
    std::scoped_lock hold(m_lock);
    if (!m_playing) return;
    setPointer(false, false);
    m_sender.leave();
    m_sender.setLink(nullptr);
    m_playing = m_paused = false;
    for (auto& [id, d] : m_devices) {
        SDL_RumbleGamepad(d.pad, 0, 0, 0);
        // What is held now was meant for the game, so it does not press anything here.
        d.navDown = d.raw.buttons;
        d.navNext = nowMs() + 1000;
    }
}

void Pads::setPaused(bool paused)
{
    std::scoped_lock hold(m_lock);
    if (paused == m_paused) return;
    m_paused = paused;
    for (auto& [id, d] : m_devices) {
        if (paused) {
            SDL_RumbleGamepad(d.pad, 0, 0, 0);
            d.navDown = d.raw.buttons;
            d.navNext = nowMs() + 1000;
        } else {
            d.held.resume(d.raw.buttons & ~pad::Start);
        }
    }
    if (paused && m_pointerOn) move(m_pointer.release());
}

void Pads::rumble(int slot, double low, double high, int ms)
{
    std::scoped_lock hold(m_lock);
    if (slot < 0 || !m_playing || m_paused) return;
    const auto level = [this](double v) { return Uint16(std::clamp(v, 0.0, 1.0) * m_strength * 65535); };
    for (auto& [id, d] : m_devices) if (d.slot == slot) SDL_RumbleGamepad(d.pad, level(low), level(high), Uint32(ms));
}

void Pads::shake(int slot)
{
    std::scoped_lock hold(m_lock);
    if (slot < 0 || m_playing) return;
    const double strength = m_strength;
    for (auto& [id, d] : m_devices) if (d.slot == slot && d.rumbles) SDL_RumbleGamepad(d.pad, Uint16(40000 * strength), Uint16(30000 * strength), 350);
}

void Pads::watch(bool on) { m_watch = on; }

void Pads::setLeading(bool on)
{
    m_leadingSeen = on;
    if (on == m_leading) return;
    m_leading = on;
    emit leadingChanged();
}

void Pads::publish()
{
    {
        std::scoped_lock hold(m_lock);
        m_count = int(m_devices.size());
    }
    emit listChanged();
}

QVariantList Pads::list() const
{
    std::scoped_lock hold(m_lock);
    QVariantList out;
    for (const auto& [id, d] : m_devices) {
        out << QVariantMap{{u"name"_s, d.name}, {u"kind"_s, d.kind}, {u"slot"_s, d.slot}, {u"battery"_s, d.battery}, {u"rumble"_s, d.rumbles}};
    }
    std::ranges::sort(out, {}, [](const QVariant& v) {
        const int s = v.toMap().value(u"slot"_s).toInt();
        return s < 0 ? 99 : s;
    });
    return out;
}

} // namespace kumori
