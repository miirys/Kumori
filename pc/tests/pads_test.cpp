// Controllers from SDL to the rig, with a virtual one in place of a real one.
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
    void plug()
    {
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT;
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.name = "Test Pad";
        m_id = SDL_AttachVirtualJoystick(&d);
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

    void cleanupTestCase()
    {
        unplug();
        m_pads.reset();
    }
};

QTEST_GUILESS_MAIN(PadsTest)
#include "pads_test.moc"
