#pragma once

#include "input/CursorProtocol.h"

#include <QPointF>

#include <functional>
#include <optional>

namespace kumori {

// One windowing system's mouse and keyboard, read on a thread of its own so that nothing here ever
// waits for the interface or for a frame. The pointer calls are made on that thread only.
class PointerBackend {
public:
    virtual ~PointerBackend() = default;

    virtual void showShape(PointerShape shape) = 0;
    // The image is in physical pixels already, for a screen of this many to one interface pixel.
    virtual void showImage(const PointerImage& image, double devicePixelRatio) = 0;
    virtual void hide() = 0;
    // The interface has the pointer back and decides what it looks like.
    virtual void release() = 0;

    // Holds the pointer still and out of sight; only movement is reported.
    virtual void lock() = 0;
    // Lets it go, at a place in the window if there is one, or else where it was before.
    virtual void unlock(std::optional<QPointF> at) = 0;

    // Sends the desktop's own shortcuts, such as Alt+Tab, to the game as well.
    virtual void grabKeyboard(bool on) = 0;

    // The game has the input. What it draws is worth more early than whole, where the desktop has
    // a way to show a picture without waiting for the screen's next refresh.
    virtual void hurry(bool) {}

    // Runs something on the input thread. Any thread.
    virtual void post(std::function<void()> work) = 0;
};

} // namespace kumori
