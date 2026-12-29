// Controllers from SDL to the rig, with a virtual one in place of a real one.
#include "pads/PadSender.h"
#include "pads/Pads.h"

#include <QSignalSpy>
#include <QTest>

#include <SDL3/SDL.h>

using namespace kumori;

namespace {

// Takes down what the rig would have been sent.
class Rig final : public InputLink {
public:
    Route route() const override { return Route::WebRtc; }
    int protocolVersion() const override { return 2; } // plain records, without an envelope
    std::uint64_t clockMicros() const override { return 1; }
    bool send(Lane lane, std::span<const std::uint8_t> m) override
    {
        std::scoped_lock hold(m_lock);
        m_sent.emplace_back(lane, QByteArray(reinterpret_cast<const char*>(m.data()), qsizetype(m.size())));
        return true;
    }
    bool sendCommand(Lane, std::uint16_t, std::span<const std::uint8_t>) override { return false; }
    void onCursor(CursorHandler) override {}

    static int u16(const QByteArray& b, int at) { return quint8(b[at]) | quint8(b[at + 1]) << 8; }
    // Buttons of the last controller record, or -1.
    int buttons() const
    {
        std::scoped_lock hold(m_lock);
        for (auto it = m_sent.rbegin(); it != m_sent.rend(); ++it) if (it->second.size() == 38) return u16(it->second, 12);
        return -1;
    }
    int bitmap() const
    {
        std::scoped_lock hold(m_lock);
        for (auto it = m_sent.rbegin(); it != m_sent.rend(); ++it) if (it->second.size() == 38) return u16(it->second, 8);
        return -1;
    }
    bool ever(int bit) const
    {
        std::scoped_lock hold(m_lock);
        return std::ranges::any_of(m_sent, [bit](const auto& s) { return s.second.size() == 38 && (u16(s.second, 12) & bit); });
    }
    std::pair<Lane, QByteArray> first() const
    {
        std::scoped_lock hold(m_lock);
        return m_sent.empty() ? std::pair(Lane::Unordered, QByteArray()) : m_sent.front();
    }
    void clear()
    {
        std::scoped_lock hold(m_lock);
        m_sent.clear();
    }

private:
    mutable std::mutex m_lock;
    std::vector<std::pair<Lane, QByteArray>> m_sent;
};

} // namespace

class PadsTest : public QObject {
    Q_OBJECT

    std::unique_ptr<Pads> m_pads;
    std::shared_ptr<Rig> m_rig = std::make_shared<Rig>();
    SDL_JoystickID m_id = 0;
    SDL_Joystick* m_stick = nullptr;

    void press(SDL_GamepadButton b, bool down) { QVERIFY(SDL_SetJoystickVirtualButton(m_stick, b, down)); }
    void tilt(SDL_GamepadAxis axis, Sint16 value) { QVERIFY(SDL_SetJoystickVirtualAxis(m_stick, axis, value)); }
    std::atomic<Uint16> m_low{0}, m_high{0};
    std::atomic<int> m_pulses{0};
    static bool SDLCALL rumble(void* data, Uint16 low, Uint16 high)
    {
        auto* test = static_cast<PadsTest*>(data);
        test->m_low = low;
        test->m_high = high;
        if (low || high) ++test->m_pulses;
        return true;
    }
    SDL_JoystickID attach()
    {
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT;
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.name = "Test Pad";
        d.userdata = this;
        d.Rumble = rumble;
        return SDL_AttachVirtualJoystick(&d);
    }
    void plug()
    {
        m_id = attach();
        QVERIFY2(m_id, SDL_GetError());
        m_stick = SDL_OpenJoystick(m_id);
        QVERIFY(m_stick);
        QTRY_COMPARE(m_pads->count(), 1);
    }
    void unplug()
    {
        SDL_CloseJoystick(std::exchange(m_stick, nullptr));
        SDL_DetachVirtualJoystick(m_id);
        QTRY_COMPARE(m_pads->count(), 0);
    }

private slots:
    void initTestCase()
    {
        m_pads = std::make_unique<Pads>();
        QTRY_VERIFY(SDL_WasInit(SDL_INIT_GAMEPAD));
        plug();
    }

    void movesTheFocus()
    {
        QSignalSpy keys(m_pads.get(), &Pads::navigate);
        press(SDL_GAMEPAD_BUTTON_DPAD_DOWN, true);
        QTRY_VERIFY(!keys.isEmpty());
        QCOMPARE(keys.first().at(0).toInt(), int(Qt::Key_Down));
        QTRY_VERIFY_WITH_TIMEOUT(keys.size() >= 3 && keys.last().at(2).toBool(), 1500); // held, so it repeats
        press(SDL_GAMEPAD_BUTTON_DPAD_DOWN, false);
        QTRY_VERIFY(!keys.last().at(1).toBool());
        keys.clear();
        press(SDL_GAMEPAD_BUTTON_SOUTH, true);
        QTRY_VERIFY(!keys.isEmpty());
        QCOMPARE(keys.first().at(0).toInt(), int(Qt::Key_Return));
        press(SDL_GAMEPAD_BUTTON_SOUTH, false);
        QTRY_COMPARE(keys.size(), 2);
        QVERIFY(m_pads->leading());
    }

    void restingStick()
    {
        m_pads->setFeel(0, 1);
        QSignalSpy scroll(m_pads.get(), &Pads::scrolled);
        tilt(SDL_GAMEPAD_AXIS_RIGHTY, 1500);
        QTest::qWait(60);
        QVERIFY(scroll.isEmpty());
        tilt(SDL_GAMEPAD_AXIS_RIGHTY, 8000);
        QTRY_VERIFY(!scroll.isEmpty());
        tilt(SDL_GAMEPAD_AXIS_RIGHTY, 5000);
        QTRY_VERIFY(scroll.last().first().toDouble() < 0.2);
        tilt(SDL_GAMEPAD_AXIS_RIGHTY, 0);
        m_pads->setFeel(0.1, 1);
    }

    void diagonal()
    {
        QSignalSpy keys(m_pads.get(), &Pads::navigate);
        tilt(SDL_GAMEPAD_AXIS_LEFTX, 22000);
        QTRY_VERIFY(!keys.isEmpty());
        QCOMPARE(keys.first().first().toInt(), int(Qt::Key_Right));
        tilt(SDL_GAMEPAD_AXIS_LEFTY, -22100);
        QTest::qWait(60);
        QCOMPARE(keys.size(), 1);
        tilt(SDL_GAMEPAD_AXIS_LEFTY, -28000);
        QTRY_VERIFY(keys.size() >= 3);
        tilt(SDL_GAMEPAD_AXIS_LEFTY, 0);
        tilt(SDL_GAMEPAD_AXIS_LEFTX, 0);
        QTest::qWait(60);
    }

    void oneControllerAtATime()
    {
        const auto other = attach();
        QVERIFY(other);
        QTRY_COMPARE(m_pads->count(), 2);
        QSignalSpy states(m_pads.get(), &Pads::stateChanged);
        m_pads->watch(true);
        tilt(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767);
        QTRY_VERIFY(states.size() >= 6);
        m_pads->watch(false);
        for (const auto& state : states) QCOMPARE(state.first().toInt(), 0);
        QCOMPARE(states.last().at(6).toDouble(), 1.0);
        m_pads->watch(true);
        SDL_CloseJoystick(std::exchange(m_stick, nullptr));
        SDL_DetachVirtualJoystick(m_id);
        QTRY_COMPARE(m_pads->count(), 1);
        QTRY_COMPARE(states.last().first().toInt(), 1);
        QCOMPARE(states.last().at(6).toDouble(), 0.0);
        m_pads->watch(false);
        SDL_DetachVirtualJoystick(other);
        QTRY_COMPARE(m_pads->count(), 0);
        plug();
    }

    void inputTest()
    {
        QSignalSpy keys(m_pads.get(), &Pads::navigate);
        m_pads->setTesting(true);
        press(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
        QTest::qWait(80);
        press(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
        press(SDL_GAMEPAD_BUTTON_EAST, true);
        QTRY_VERIFY_WITH_TIMEOUT(!m_pads->testing(), 2000);
        QVERIFY(keys.isEmpty());
        press(SDL_GAMEPAD_BUTTON_EAST, false);
        QTest::qWait(80);
        for (const auto& key : keys) QVERIFY(!key.at(1).toBool());
    }

    void continuousHaptics()
    {
        m_pulses = 0;
        m_pads->buzz(1, 0, true);
        QTRY_COMPARE(m_low.load(), 65535);
        QCOMPARE(m_high.load(), 0);
        QTRY_VERIFY_WITH_TIMEOUT(m_pulses.load() >= 3, 1400);
        QVERIFY(m_low.load() >= 65534);
        m_pads->buzz(0, 1, true);
        QTRY_COMPARE(m_high.load(), 65535);
        QCOMPARE(m_low.load(), 0);
        m_pads->calm();
        QCOMPARE(m_high.load(), 0);
        QVERIFY(!m_pads->shaking());
        QTest::qWait(500);
        QCOMPARE(m_high.load(), 0);
    }

    void vibration()
    {
        m_pads->setFeel(0.1, 0.5);
        m_pads->shake(0);
        QCOMPARE(m_low.load(), 20000);
        QCOMPARE(m_high.load(), 15000);
        m_pads->setFeel(0.1, 0);
        m_pads->shake(0);
        QCOMPARE(m_low.load(), 0);
        QCOMPARE(m_high.load(), 0);
        m_pads->setFeel(0.1, 1);
        m_pads->play(m_rig);
        m_pads->rumble(0, 1, 1, 1000);
        QCOMPARE(m_low.load(), 65535);
        m_pads->setPaused(true);
        m_pads->rumble(0, 1, 1, 1000);
        QCOMPARE(m_low.load(), 0);
        m_pads->setPaused(false);
        m_pads->rumble(0, 1, 1, 1000);
        m_pads->stop();
        QCOMPARE(m_low.load(), 0);
    }

    void connecting()
    {
        m_rig->clear();
        QSignalSpy keys(m_pads.get(), &Pads::navigate);
        m_pads->play(m_rig, true);
        press(SDL_GAMEPAD_BUTTON_EAST, true);
        QTRY_VERIFY(!keys.isEmpty());
        QCOMPARE(keys.first().first().toInt(), int(Qt::Key_Escape));
        QTRY_COMPARE(m_rig->buttons(), 0);
        m_pads->setPaused(false);
        QTest::qWait(60);
        QVERIFY(!m_rig->ever(pad::B));
        press(SDL_GAMEPAD_BUTTON_EAST, false);
        m_pads->stop();
    }

    void playsTheGame()
    {
        m_rig->clear();
        m_pads->play(m_rig);
        // The rig reads a pad only after it was announced at rest, on the lane that keeps order.
        QTRY_VERIFY(m_rig->bitmap() == 0x0101);
        QCOMPARE(m_rig->first().first, InputLink::Lane::Ordered);
        press(SDL_GAMEPAD_BUTTON_SOUTH, true);
        QTRY_VERIFY(m_rig->buttons() & pad::A);
        press(SDL_GAMEPAD_BUTTON_SOUTH, false);
        QTRY_COMPARE(m_rig->buttons(), 0);
    }

    void startIsTheGames()
    {
        m_rig->clear();
        QSignalSpy menu(m_pads.get(), &Pads::menuAsked);
        press(SDL_GAMEPAD_BUTTON_START, true);
        QTest::qWait(60);
        press(SDL_GAMEPAD_BUTTON_START, false);
        QTRY_VERIFY(m_rig->ever(pad::Start));
        QTRY_COMPARE(m_rig->buttons(), 0);
        QCOMPARE(menu.size(), 0);
    }

    void heldStartIsKumoris()
    {
        m_rig->clear();
        QSignalSpy menu(m_pads.get(), &Pads::menuAsked);
        press(SDL_GAMEPAD_BUTTON_START, true);
        QTRY_COMPARE_WITH_TIMEOUT(menu.size(), 1, 1500);
        m_pads->setPaused(true);
        QSignalSpy keys(m_pads.get(), &Pads::navigate);
        press(SDL_GAMEPAD_BUTTON_START, false);
        press(SDL_GAMEPAD_BUTTON_DPAD_UP, true);
        QTRY_VERIFY(!keys.isEmpty());
        press(SDL_GAMEPAD_BUTTON_DPAD_UP, false);
        press(SDL_GAMEPAD_BUTTON_EAST, true); // closes the menu, and is still down when the game is back
        QTRY_VERIFY(keys.last().at(0).toInt() == Qt::Key_Escape);
        m_pads->setPaused(false);
        QTest::qWait(60);
        press(SDL_GAMEPAD_BUTTON_EAST, false);
        QTest::qWait(60);
        QVERIFY(!m_rig->ever(pad::Start));
        QVERIFY(!m_rig->ever(pad::Up));
        QVERIFY(!m_rig->ever(pad::B));
    }

    void leavesAndComesBack()
    {
        QSignalSpy says(m_pads.get(), &Pads::notice);
        unplug();
        QTRY_VERIFY(m_rig->bitmap() == 0);
        plug();
        QTRY_VERIFY(m_rig->bitmap() == 0x0101);
        QTRY_COMPARE(says.size(), 2);
        m_pads->stop();
    }

    // On the native route the sticks never wait for a lost packet, and a press never overtakes another.
    void lanes()
    {
        struct Native final : InputLink {
            Route route() const override { return Route::Nvst; }
            int protocolVersion() const override { return 3; }
            std::uint64_t clockMicros() const override { return now; }
            bool send(Lane, std::span<const std::uint8_t>) override { return false; }
            bool sendCommand(Lane lane, std::uint16_t, std::span<const std::uint8_t> p) override
            {
                said.push_back(lane);
                if (lane != Lane::Ordered) numbers.push_back(p[11] << 8 | p[12]);
                return true;
            }
            void onCursor(CursorHandler) override {}
            std::vector<Lane> said;
            std::vector<int> numbers;
            std::uint64_t now = 1;
        };
        using Lane = InputLink::Lane;
        const auto link = std::make_shared<Native>();
        PadSender sender;
        sender.setLink(link);
        const auto lane = [&](int slot, const PadState& s) {
            link->said.clear();
            sender.state(slot, 0b11, s);
            return link->said.back();
        };
        const auto later = [&](int ms) { link->now += std::uint64_t(ms) * 1000; };
        QCOMPARE(lane(0, {}), Lane::Unordered);
        QCOMPARE(link->said.front(), Lane::Ordered); // the pads are announced first
        QCOMPARE(lane(0, {.lx = 9000}), Lane::Unordered);
        QCOMPARE(lane(0, {.buttons = pad::A, .lx = 9000}), Lane::Steps);
        QCOMPARE(lane(1, {.lx = 9000}), Lane::Unordered); // each pad for itself
        later(60);
        QCOMPARE(lane(0, {.lx = 9000}), Lane::Steps);
        later(60);
        QCOMPARE(lane(0, {.lx = 20000}), Lane::Steps); // must not get there before the tap
        later(100);
        QCOMPARE(lane(0, {.lx = 21000}), Lane::Unordered);
        QCOMPARE(lane(0, {.rt = 20, .lx = 21000}), Lane::Unordered);
        QCOMPARE(lane(0, {.rt = 255, .lx = 21000}), Lane::Steps);
        later(200);
        QCOMPARE(lane(0, {.rt = 200, .lx = 21000}), Lane::Unordered); // held
        QCOMPARE(link->numbers, (std::vector{1, 2, 3, 1, 4, 5, 6, 7, 8, 9}));
    }

    void cleanupTestCase()
    {
        unplug();
        m_pads.reset();
    }
};

QTEST_GUILESS_MAIN(PadsTest)
#include "pads_test.moc"
