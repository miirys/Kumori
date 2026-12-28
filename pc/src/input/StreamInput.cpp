#include "input/StreamInput.h"

#include "input/WindowInput.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPlatformSurfaceEvent>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QThreadPool>

namespace kumori {

Q_LOGGING_CATEGORY(lcInput, "kumori.input")

namespace {

// Pointer images in a layout nobody has worked out yet are kept, a few of them, so that one
// evening of play is enough to work it out.
void keepUnknownPointer(const QByteArray& payload)
{
    constexpr int kMost = 20;
    const QDir folder(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/kumori/pointer-samples");
    if (!folder.mkpath(".") || folder.entryList(QDir::Files).size() >= kMost)
        return;
    QFile file(folder.filePath(QString::number(qHashBits(payload.constData(), std::size_t(payload.size()), 0), 16) + ".bin"));
    if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        file.write(payload);
        qCInfo(lcInput) << "kept a pointer image that could not be read:" << file.fileName();
    }
}

} // namespace

StreamInput::StreamInput(QObject* parent) : QObject(parent)
{
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &StreamInput::updateClipboard);
}

StreamInput::~StreamInput()
{
    if (m_link)
        m_link->onCursor({});
    m_input.reset();
    if (m_window)
        m_window->unsetCursor();
}

QScreen* StreamInput::screen() const
{
    return m_window ? m_window->screen() : nullptr;
}

void StreamInput::attach(QQuickWindow* window)
{
    if (m_window == window)
        return;
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
        if (m_input)
            m_input->setWindow(0);
    }
    m_window = window;
    if (!window)
        return;

    if (!m_input) {
        // All of these come from the input thread.
        InputCore::Events events{
            .action = [this](StreamAction action, std::uint32_t time) {
                QMetaObject::invokeMethod(this, [=, this] { onAction(action, time); }, Qt::QueuedConnection);
            },
            .activeChanged = [this](bool active) { m_active = active; },
            .relativeChanged = [this](bool relative) {
                QMetaObject::invokeMethod(this, [=, this] { onRelative(relative); }, Qt::QueuedConnection);
            },
            .activity = [this] {
                using namespace std::chrono;
                m_lastActivityMs.store(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count(),
                                       std::memory_order_relaxed);
            },
            .unknownPointer = [](std::span<const std::uint8_t> bytes) {
                QThreadPool::globalInstance()->start(
                    [copy = QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()))] {
                        keepUnknownPointer(copy);
                    });
            },
            .steered = [this](std::optional<QPointF> at, PointerShape shape, const PointerImage& image) {
                QMetaObject::invokeMethod(this, [=, this] { onSteered(at, shape, image); }, Qt::QueuedConnection);
            },
        };
        WindowInput::Hooks hooks{
            .toolkitPointer = [this] {
                QMetaObject::invokeMethod(this, &StreamInput::onToolkitPointer, Qt::QueuedConnection);
            },
            .needsFrame = [this] {
                QMetaObject::invokeMethod(this, [this] { if (m_window) m_window->update(); }, Qt::QueuedConnection);
            },
        };
#ifdef Q_OS_WIN
        m_input = makeWindowsInput(std::move(events), std::move(hooks));
#else
        if (auto* wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>())
            m_input = makeWaylandInput(wayland->display(), std::move(events), std::move(hooks));
        else if (auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>())
            m_input = makeX11Input(x11->display(), std::move(events), std::move(hooks));
#endif
        if (!m_input) {
            qCWarning(lcInput) << "no mouse or keyboard for the stream on" << QGuiApplication::platformName();
            return;
        }
        updateClipboard();
    }

    window->installEventFilter(this);
    // Said before the system's window goes away, unlike the event for it.
    connect(window, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible)
            m_input->setWindow(0);
    });
    connect(window, &QQuickWindow::frameSwapped, this, [input = m_input.get()] { input->frameCommitted(); },
            Qt::DirectConnection);
    updateWindow();
}

void StreamInput::setLink(std::shared_ptr<InputLink> link)
{
    if (link == m_link)
        return;
    if (m_link)
        m_link->onCursor({});
    const auto old = std::exchange(m_link, link);
    if (!m_input)
        return;
    m_input->post([this, old, link] {
        m_input->core().setLink(link);
        // A transport must not end on the input thread, so the last hold on it goes back.
        QMetaObject::invokeMethod(this, [old] {}, Qt::QueuedConnection);
    });
    if (link) {
        // It may still be hidden from steering the menus with keys or a controller.
        if (m_window)
            m_window->setCursor(Qt::ArrowCursor);
        link->onCursor([input = m_input.get()](InputLink::CursorSource source, std::span<const std::uint8_t> bytes) {
            input->post([input, source, copy = std::vector(bytes.begin(), bytes.end())] {
                input->core().cursorMessage(source, copy);
            });
        });
    }
}

void StreamInput::setPicture(const QRectF& rect, const QSize& streamSize)
{
    m_picture = rect;
    m_streamSize = streamSize;
    updateWindow();
}

void StreamInput::setMenuOpen(bool open)
{
    m_menuOpen = open;
    if (m_input)
        m_input->post([input = m_input.get(), open] { input->core().setMenuOpen(open); });
}

void StreamInput::setShortcuts(std::vector<StreamShortcut> shortcuts)
{
    if (m_input)
        m_input->post([input = m_input.get(), shortcuts] { input->core().setShortcuts(shortcuts); });
}

void StreamInput::setKeyboardGrab(bool on)
{
    if (m_input)
        m_input->post([input = m_input.get(), on] { input->core().setKeyboardGrab(on); });
}

void StreamInput::setSteered(bool on)
{
    if (m_input)
        m_input->post([input = m_input.get(), on] { input->core().setSteered(on); });
}

void StreamInput::steer(const PadPointer::Step& step)
{
    if (!m_input)
        return;
    m_input->post([input = m_input.get(), step] {
        auto& core = input->core();
        if (step.dx || step.dy)
            core.steer(step.dx, step.dy);
        constexpr std::pair<std::uint16_t, MouseButton> buttons[] = {
            {pad::A, MouseButton::Left}, {pad::X, MouseButton::Middle}, {pad::B, MouseButton::Right}};
        for (const auto& [bit, button] : buttons) {
            if (step.pressed & bit)
                core.button(button, true);
            if (step.released & bit)
                core.button(button, false);
        }
        if (step.wheel)
            core.wheel(step.wheel);
    });
}

// The system's shapes, drawn here: its own pointer cannot be moved for the player everywhere.
static PointerImage drawnPointer(PointerShape shape, double ratio)
{
    const bool text = shape == PointerShape::Text;
    QPainterPath path;
    if (text) {
        path.addRect(5, 1, 2, 18);
        path.addRect(2, 1, 8, 1.5);
        path.addRect(2, 17.5, 8, 1.5);
        path = path.simplified();
    } else {
        path.addPolygon(QPolygonF{{1.5, 1.5}, {1.5, 18}, {5.4, 14.3}, {8, 20.2}, {10.7, 19}, {8.2, 13.3}, {13.4, 13.1}});
        path.closeSubpath();
    }
    PointerImage out;
    out.pixels = QImage((QSizeF(text ? 12 : 16, 22) * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
    out.pixels.fill(Qt::transparent);
    QPainter p(&out.pixels);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(ratio, ratio);
    p.strokePath(path, QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.fillPath(path, Qt::black);
    out.hotspot = ((text ? QPointF(6, 10) : QPointF(1.5, 1.5)) * ratio).toPoint();
    return out;
}

void StreamInput::onSteered(std::optional<QPointF> at, PointerShape shape, const PointerImage& image)
{
    if (!at || !m_window) {
        emit pointerMoved({}, {}, {});
        return;
    }
    if (!image.pixels.isNull()) {
        emit pointerMoved(*at, image.pixels, image.hotspot);
        return;
    }
    const double ratio = m_window->devicePixelRatio();
    if (m_drawn.pixels.isNull() || m_drawnShape != shape || m_drawnRatio != ratio) {
        m_drawn = drawnPointer(shape, ratio);
        m_drawnShape = shape;
        m_drawnRatio = ratio;
    }
    emit pointerMoved(*at, m_drawn.pixels, m_drawn.hotspot);
}

void StreamInput::typeText(const QString& text)
{
    if (m_input && !text.isEmpty())
        m_input->post([input = m_input.get(), utf8 = text.toStdString()] { input->core().typeText(utf8); });
}

void StreamInput::tapKey(int vk)
{
    if (m_input)
        m_input->post([input = m_input.get(), vk] { input->core().tap(std::uint16_t(vk)); });
}

void StreamInput::updateClipboard()
{
    if (!m_input)
        return;
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    m_input->post([input = m_input.get(), can = data && data->hasText()] { input->core().setCanPaste(can); });
}

void StreamInput::updateWindow()
{
    if (!m_input || !m_window)
        return;
    const double ratio = m_window->devicePixelRatio();
    m_input->setContent(m_window->frameMargins(), m_window->size(), ratio);
    m_input->post([input = m_input.get(), picture = m_picture, size = m_streamSize, ratio] {
        input->core().setPicture(picture, size, ratio);
    });
    if (m_window->handle() && m_window->isVisible())
        m_input->setWindow(m_window->winId());
}

void StreamInput::onAction(StreamAction action, std::uint32_t time)
{
    if (action == StreamAction::Paste) {
        typeText(QGuiApplication::clipboard()->text());
        return;
    }
    m_shortcutTime = time;
    emit shortcut(Shortcut(int(action)));
}

void StreamInput::onRelative(bool relative)
{
    m_relative = relative;
    // The toolkit sets its own picture whenever the pointer comes in. Having it agree avoids a
    // flash of the arrow.
    if (m_active && m_window) {
        m_window->setCursor(relative ? Qt::BlankCursor : Qt::ArrowCursor);
        m_input->toolkitTookPointer();
    }
    emit relativeChanged(relative);
}

void StreamInput::onToolkitPointer()
{
    if (m_window)
        m_window->setCursor(Qt::ArrowCursor);
    // The game may have taken it back in the meantime.
    if (m_input)
        m_input->toolkitTookPointer();
}

// The interface hears about every key as well, a moment sooner or later. A key that went to the
// game, or that was a shortcut, must not also work the menu that the shortcut opened.
bool StreamInput::holdBackKey(QKeyEvent& event)
{
    const quint32 code = event.nativeScanCode();
    if (event.type() == QEvent::KeyRelease)
        return event.isAutoRepeat() ? m_heldBack.contains(code) : m_heldBack.erase(code) > 0;
    if (event.isAutoRepeat() && m_heldBack.contains(code))
        return true;
    // Kumori's own, from Tab or a controller, carry no time and are never old.
    const bool before = m_shortcutTime && event.timestamp() && std::int32_t(std::uint32_t(event.timestamp()) - *m_shortcutTime) <= 0;
    if (!before && (m_menuOpen || !m_active))
        return false;
    if (event.type() == QEvent::KeyPress)
        m_heldBack.insert(code);
    return true;
}

bool StreamInput::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::ShortcutOverride:
        if (holdBackKey(static_cast<QKeyEvent&>(*event))) {
            event->accept();
            return true;
        }
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::Wheel:
        if (m_active && !m_menuOpen) {
            event->accept();
            return true;
        }
        break;
    case QEvent::Enter:
        if (m_input)
            m_input->toolkitTookPointer();
        break;
    case QEvent::Expose:
    case QEvent::Resize:
    case QEvent::DevicePixelRatioChange:
        updateWindow();
        break;
    case QEvent::PlatformSurface:
        if (static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            m_input->setWindow(0);
        break;
    default: break;
    }
    return QObject::eventFilter(watched, event);
}

} // namespace kumori
