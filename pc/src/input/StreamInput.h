#pragma once

#include "stream/InputLink.h"

#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QString>

#include <atomic>
#include <memory>

class QQuickWindow;

namespace kumori {

// Mouse, keyboard and cursor for a running stream. The stream page owns one and tells it where
// the picture is; it reads the devices, speaks to the rig through InputLink, and says when the
// player used one of the stream's shortcuts.
class StreamInput : public QObject {
    Q_OBJECT

public:
    enum class Shortcut {
        Menu,
        Stats,
        Fullscreen,
        ReleasePointer,
        Microphone,
        Paste,
        EndGame,
    };
    Q_ENUM(Shortcut)

    explicit StreamInput(QObject* parent = nullptr);
    ~StreamInput() override;

    // The window the stream is shown in, for as long as the stream lives.
    void attach(QQuickWindow* window);

    // A transport came up, or was replaced after a reconnect. Null when it went away.
    void setLink(std::shared_ptr<InputLink> link);

    // Where the picture sits in the window, in device independent pixels without the black bars,
    // and the size the rig is drawing at.
    void setPicture(const QRectF& rect, const QSize& streamSize);

    // While the menu, a dialog or the keyboard is open the player has the system's pointer back
    // and nothing reaches the game. Held keys and buttons are let go on the way in.
    void setMenuOpen(bool open);

    // Types text into the game.
    void typeText(const QString& text);

    // Milliseconds on the steady clock of the last key, button or movement, for the idle clock.
    std::int64_t lastActivityMs() const { return m_lastActivityMs.load(std::memory_order_relaxed); }

signals:
    void shortcut(kumori::StreamInput::Shortcut which);
    // The game took or gave back the pointer (mouse-look).
    void relativeChanged(bool relative);

private:
    std::atomic<std::int64_t> m_lastActivityMs{0};
    QPointer<QQuickWindow> m_window;
    std::shared_ptr<InputLink> m_link;
    QRectF m_picture;
    QSize m_streamSize;
    bool m_menuOpen = false;
};

} // namespace kumori
