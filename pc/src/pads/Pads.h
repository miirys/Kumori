#pragma once

#include "pads/PadSender.h"

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <map>
#include <mutex>
#include <thread>

struct SDL_Gamepad;

namespace kumori {

// Every game controller plugged into this computer. A thread of its own reads them, so a busy
// interface never delays a button. While a stream plays they belong to the game; everywhere else
// they move Kumori's own focus.
class Pads : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("One per app")
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    Q_PROPERTY(int count READ count NOTIFY listChanged)
    // The last thing touched was a controller, so hints and focus follow it.
    Q_PROPERTY(bool leading READ leading NOTIFY leadingChanged)

    // The input test has the controllers: nothing they do moves the menus.
    Q_PROPERTY(bool testing READ testing WRITE setTesting NOTIFY testingChanged)
    Q_PROPERTY(bool shaking READ shaking NOTIFY shakingChanged)
    // A controller works as the mouse in the game.
    Q_PROPERTY(bool pointer READ pointerOn WRITE setPointerOn NOTIFY pointerChanged)

public:
    explicit Pads(QObject* parent = nullptr);
    ~Pads() override;

    // For the Controllers page: name, slot, battery (-1 unknown), rumble, buttons and sticks.
    QVariantList list() const;
    int count() const { return m_count; }
    bool leading() const { return m_leading; }
    void setLeading(bool on);
    unsigned connected() const { return m_slots; }
    bool pointerOn() const { return m_pointerOn; }
    void setPointerOn(bool on);

    // While connecting the rig sees the controllers at rest, just as over the menu.
    void play(std::shared_ptr<InputLink> link, bool paused = false);
    void stop();
    // Kumori's menu is open over the game: it sees every controller at rest.
    void setPaused(bool paused);
    void setPointerSpeed(double speed) { m_pointerSpeed = speed; }
    // How far a stick moves before it counts, and how strongly a game may shake: parts of one.
    void setFeel(double deadZone, double strength) { m_deadZone = deadZone, m_strength = strength; }
    void rumble(int slot, double low, double high, int ms);

    // Live state on the Controllers page costs a redraw per report, so only while it is open.
    Q_INVOKABLE void watch(bool on);
    Q_INVOKABLE void shake(int slot);
    bool testing() const { return m_testing; }
    void setTesting(bool on);
    void setMenuHaptics(bool on) { m_menuHaptics = on; }
    // The haptics test, 0 to 1 for each motor. It goes on until calm() when it is to keep going.
    Q_INVOKABLE void buzz(double low, double high, bool keep);
    Q_INVOKABLE void calm();
    bool shaking() const { return m_shaking; }

signals:
    void listChanged();
    void leadingChanged();
    void stateChanged(int slot, int buttons, double lx, double ly, double rx, double ry, double lt, double rt);
    void menuAsked();
    void activity();
    void testingChanged();
    void shakingChanged();
    // How long B has been held to leave the input test, 0 to 1.
    void leaving(double part);
    void pointerChanged(bool on);
    // Movement, wheel and buttons in mouse mode.
    void steered(const kumori::PadPointer::Step& step);
    void notice(const QString& text);
    // A button for Kumori's own screens, as a key press.
    void navigate(int key, bool down, bool repeat);
    // Right stick travel for scrolling a page, -1 to 1.
    void scrolled(double dy);

private:
    struct Device {
        SDL_Gamepad* pad = nullptr;
        QString name;
        QString kind;
        int slot = -1;
        PadState raw, sent;
        std::int64_t sentAt = 0;
        MenuGesture menu;
        HeldButtons held;
        ActivityGate gate;
        Chord chord;
        std::uint16_t navDown = 0;
        std::int64_t navNext = 0;
        bool scrolling = false;
        int battery = -1;
        bool rumbles = false;
    };

    void run();
    void open(std::uint32_t id);
    void close(std::uint32_t id);
    void read(Device& d);
    void step(Device& d, std::int64_t now);
    void steer(Device& d, std::int64_t now);
    void setPointer(bool on, bool say);
    void move(const PadPointer::Step& s);
    void publish();
    void tick(Device& d, MenuTicks::Kind kind, std::int64_t now);
    void test(Device& d, std::int64_t now);
    void hush();
    unsigned mask() const;

    std::thread m_thread;
    std::atomic<bool> m_quit{false}, m_watch{false};
    std::atomic<double> m_pointerSpeed{1};
    std::atomic<double> m_deadZone = 0.1, m_strength = 1;
    std::atomic<unsigned> m_slots{0};
    std::atomic<bool> m_leadingSeen{false}, m_testing{false}, m_shaking{false}, m_menuHaptics{true}, m_pointerOn{false};

    mutable std::mutex m_lock; // everything below
    std::map<std::uint32_t, Device> m_devices;
    int m_watched = -1, m_pointerSlot = -1;
    PadSender m_sender;
    bool m_playing = false, m_paused = false;
    PadPointer m_pointer;
    MenuTicks m_ticks;
    std::int64_t m_leaveFrom = 0, m_testUsed = 0, m_renewAt = 0;
    bool m_alternate = false;
    double m_buzzLow = 0, m_buzzHigh = 0;
    std::int64_t m_pointerAt = 0;

    int m_count = 0;
    bool m_leading = false;
};

} // namespace kumori
