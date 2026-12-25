#pragma once

#include "input/InputCore.h"
#include "input/PointerBackend.h"

#include <QMargins>
#include <QSize>
#include <QString>

#include <cstdint>
#include <functional>
#include <memory>

namespace kumori {

// The mouse and keyboard over one window. The interface's thread makes one, tells it about the
// window, and otherwise reaches it through `post`.
class WindowInput : public PointerBackend {
public:
    struct Hooks {
        // The interface should put its own pointer back.
        std::function<void()> toolkitPointer;
        // The next frame of the window has to be committed for a change to count.
        std::function<void()> needsFrame;
    };

    // Only to be used inside `post`.
    virtual InputCore& core() = 0;

    // The system's handle for the window, or 0 before it goes away. Returns once the old one is
    // let go.
    virtual void setWindow(std::uintptr_t handle) = 0;
    // The frame the toolkit itself draws around the content, and the content's size, both in
    // interface pixels.
    virtual void setContent(const QMargins& frame, const QSize& size, double devicePixelRatio) = 0;
    // The toolkit set a pointer picture of its own over the window.
    virtual void toolkitTookPointer() = 0;
    virtual void frameCommitted() {}
};

#ifdef Q_OS_WIN

std::unique_ptr<WindowInput> makeWindowsInput(InputCore::Events events, WindowInput::Hooks hooks);

#else

// Names a pointer theme may have a shape under, best first, ending in a null.
const char* const* themeNames(PointerShape shape);

// Both take the toolkit's own connection. X11 opens a second one to the same server.
std::unique_ptr<WindowInput> makeWaylandInput(void* display, InputCore::Events events, WindowInput::Hooks hooks);
std::unique_ptr<WindowInput> makeX11Input(void* toolkitDisplay, InputCore::Events events, WindowInput::Hooks hooks);

// XKB's name for the layout that is switched on, or empty. For the interface's thread, on the
// toolkit's connection.
QString waylandLayoutName(void* display);
QString x11LayoutName(void* display);

#endif

} // namespace kumori
