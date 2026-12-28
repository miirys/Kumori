#pragma once

#include "input/CursorProtocol.h"
#include "input/Keys.h"
#include "pads/PadLogic.h"
#include "stream/InputLink.h"

#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QString>

#include <atomic>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class QKeyEvent;
class QQuickWindow;
class QScreen;

namespace kumori {

class WindowInput;

// Mouse, keyboard and cursor for a running stream. The stream page owns one and tells it where
// the picture is; it reads the devices, speaks to the rig through InputLink, and says when the
// player used one of the stream's shortcuts.
//
// While the game has the mouse and keyboard the window's own mouse and key events are held back,
// so nothing in the interface reacts to them.
class StreamInput : public QObject {
    Q_OBJECT

public:
    // Same order as StreamAction. Paste is done in here and never reported.
    enum class Shortcut {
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
    Q_ENUM(Shortcut)

    explicit StreamInput(QObject* parent = nullptr);
    ~StreamInput() override;

    // The window the stream is shown in, for as long as the stream lives.
    void attach(QQuickWindow* window);
    QScreen* screen() const;

    // A transport came up, or was replaced after a reconnect. Null when it went away.
    void setLink(std::shared_ptr<InputLink> link);

    // Where the picture sits in the window, in device independent pixels without the black bars,
    // and the size the rig is drawing at.
    void setPicture(const QRectF& rect, const QSize& streamSize);

    // While the menu, a dialog or the keyboard is open the player has the system's pointer back
    // and nothing reaches the game. Held keys and buttons are let go on the way in.
    void setMenuOpen(bool open);

    // The shortcuts taken from the game. Starts as defaultStreamShortcuts().
    void setShortcuts(std::vector<StreamShortcut> shortcuts);

    // Sends Alt+Tab, the Super key and the like to the game instead of the desktop.
    void setKeyboardGrab(bool on);

    // A controller works as the mouse.
    void setSteered(bool on);
    void steer(const PadPointer::Step& step);

    // Types text into the game.
    void typeText(const QString& text);
    // Presses one key in the game, by its Windows key code.
    void tapKey(int vk);

    // Milliseconds on the steady clock of the last key, button or movement, for the idle clock.
    std::int64_t lastActivityMs() const { return m_lastActivityMs.load(std::memory_order_relaxed); }

signals:
    void shortcut(kumori::StreamInput::Shortcut which);
    // The game took or gave back the pointer (mouse-look).
    void relativeChanged(bool relative);
    // Where to draw the pointer a controller moves, in the window, and its picture. No picture, no pointer.
    void pointerMoved(QPointF at, const QImage& picture, QPoint hotspot);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onAction(StreamAction action, std::uint32_t time);
    void onRelative(bool relative);
    void onToolkitPointer();
    void onSteered(std::optional<QPointF> at, PointerShape shape, const PointerImage& image);
    void updateWindow();
    void updateClipboard();
    bool holdBackKey(QKeyEvent& event);

    std::unique_ptr<WindowInput> m_input;
    std::atomic<std::int64_t> m_lastActivityMs{0};
    std::atomic<bool> m_active{false};
    QPointer<QQuickWindow> m_window;
    std::shared_ptr<InputLink> m_link;
    QRectF m_picture;
    QSize m_streamSize;
    PointerImage m_drawn;
    PointerShape m_drawnShape = PointerShape::Hidden;
    double m_drawnRatio = 0;
    bool m_menuOpen = false;
    bool m_relative = false;
    std::optional<std::uint32_t> m_shortcutTime;
    std::set<quint32> m_heldBack;
};

} // namespace kumori
