#pragma once

#include "input/CursorProtocol.h"
#include "input/InputRecords.h"
#include "input/Keys.h"
#include "input/PointerBackend.h"

#include <QRectF>
#include <QSize>

#include <chrono>
#include <deque>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <vector>

namespace kumori {

// Decides what the pointer does and what the rig hears. Knows no windowing system and lives on the
// input thread.
//
// The rig says what the game does with its pointer. While the game shows one, the system draws it
// and the rig gets positions. While the game hides it, the pointer is locked and the rig gets raw
// movement. The switch happens the moment the rig says so, also with a button held: turning the
// camera with the right button down depends on it.
//
// One exception: a rig's desktop often has no pointer for a moment after a window was dropped. That
// is not mouse-look, so what is on screen stays there unless it lasts. Once the game has been in
// mouse-look for real it is not the desktop any more, and from then on the pointer goes at once.
class InputCore {
public:
    using Clock = std::chrono::steady_clock;

    struct Events {
        // `time` is the key press's own, as the windowing system stamped it.
        std::function<void(StreamAction, std::uint32_t time)> action;
        // The game has the mouse and keyboard, or no longer does.
        std::function<void(bool)> activeChanged;
        std::function<void(bool)> relativeChanged;
        std::function<void()> activity;
        // A pointer image in a layout nobody knows yet.
        std::function<void(std::span<const std::uint8_t>)> unknownPointer;
        // Where a controller's pointer is in the window and what it looks like, or no place for none.
        // The image is in the screen's own pixels, and null for one of the system's shapes.
        std::function<void(std::optional<QPointF> at, PointerShape shape, const PointerImage& image)> steered;
    };

    InputCore(PointerBackend& backend, Events events, std::function<Clock::time_point()> clock = Clock::now);

    void setLink(std::shared_ptr<InputLink> link);
    void setPicture(const QRectF& rect, const QSize& streamSize, double devicePixelRatio);
    void setMenuOpen(bool open);
    void setShortcuts(std::vector<StreamShortcut> shortcuts) { m_shortcuts = std::move(shortcuts); }
    // Paste is only taken from the game while there is something to paste.
    void setCanPaste(bool can) { m_canPaste = can; }
    void setKeyboardGrab(bool on);
    void typeText(const std::string& utf8);
    // One press and release, from the typing panel.
    void tap(std::uint16_t vk);
    void cursorMessage(InputLink::CursorSource source, std::span<const std::uint8_t> bytes);

    // A controller has the pointer. It starts where the mouse left it, moves in the game's own pixels
    // and stays in the picture. The system's pointer is hidden for that long and `steered` says
    // where to draw one. The mouse gets it back by moving.
    void setSteered(bool on);
    void steer(double dx, double dy);

    // From the backend.
    void focusChanged(bool focused);
    void pointerAt(QPointF inWindow);
    void pointerBy(double dx, double dy);
    void button(MouseButton button, bool down);
    void wheel(double delta);
    // `latin` is the letter the player's layout puts on the key, for shortcuts, or 0.
    void key(std::uint32_t linuxCode, char latin, bool down, std::uint32_t time);
    void locksChanged(std::uint8_t state);

    // Sends the movement gathered so far. Returns when to call again, if some had to wait.
    std::optional<Clock::time_point> flush(Clock::time_point now);

    bool active() const { return m_active; }
    // The game wants movement, not places.
    bool relative() const { return m_cursor.relative(); }

private:
    void update();
    void press(std::uint16_t vk);
    struct Change {
        std::uint16_t key = 0, modifiers = 0;
        std::optional<MouseButton> button;
        bool down = false;
    };
    void send(Change change);
    void retry();
    void releaseHeld();
    void sendMovement();
    void sendPosition(bool ordered);
    void sendLocks();
    void showPointer();
    void holdPointer(Clock::time_point until, bool moving);
    void stopLingering();
    void sayWhetherLocked();
    void saySteered();

    enum class Shown { Nothing, Toolkit, Hidden, Locked, Shape, Image, Steered };

    PointerBackend& m_backend;
    Events m_events;
    std::function<Clock::time_point()> m_clock;
    std::shared_ptr<InputLink> m_link;
    std::optional<InputRecords> m_rig;

    QRectF m_picture;
    QSize m_stream;
    double m_ratio = 1;

    CursorModel m_cursor;
    Shown m_shown = Shown::Nothing;
    bool m_pointerDirty = true;
    bool m_drawnInVideo = false; // what the rig was told last
    bool m_wantInVideo = false;

    // The left button took hold of something here, and let go of it then.
    std::optional<QPointF> m_dragFrom;
    std::optional<Clock::time_point> m_dropped;
    std::optional<Clock::time_point> m_pressed; // a key or another button, down or up
    // The game hid its pointer, but ours stays up until then in case that was only a gap.
    std::optional<Clock::time_point> m_lingerUntil;
    std::optional<Clock::time_point> m_clicked; // the left button, down or up
    std::optional<QPointF> m_lookFrom; // it only stays up while the mouse stays near here
    bool m_saidLocked = false;
    std::optional<Clock::time_point> m_lockedAt; // since when the game has the bare movement
    double m_looked = 0;     // how far the mouse went since
    bool m_looks = false;    // the game has been in mouse-look

    bool m_focused = false;
    bool m_menuOpen = false;
    bool m_active = false;
    bool m_grab = false;
    bool m_canPaste = false;

    std::optional<QPointF> m_at;
    std::optional<QPointF> m_mouseAt; // the system's pointer, whoever moves ours
    bool m_steered = false;
    QPoint m_sentAt{-1, -1};
    bool m_moved = false;
    double m_dx = 0;
    double m_dy = 0;
    double m_wheel = 0;
    Clock::time_point m_lastSent{};
    // When to repeat the last place on the lane that loses nothing.
    std::optional<Clock::time_point> m_restAt;

    std::set<std::uint16_t> m_keys;
    std::set<std::uint16_t> m_heldModifiers; // down on the desk, whoever is listening
    std::set<MouseButton> m_buttons;
    std::deque<Change> m_pending;
    std::uint16_t m_modifiers = 0;
    std::uint8_t m_locks = 0;
    std::optional<std::uint8_t> m_sentLocks;
    std::vector<StreamShortcut> m_shortcuts = defaultStreamShortcuts();
};

} // namespace kumori
