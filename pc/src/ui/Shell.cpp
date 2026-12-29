#include "ui/Shell.h"

#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"

#ifdef Q_OS_LINUX
#include <QWaylandCompositor>
#endif
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QHash>
#include <QKeyEvent>
#include <QLocale>
#include <QLoggingCategory>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQmlIncubationController>
#include <QScreen>
#include <QSysInfo>
#include <QtQuick/private/qquickwindow_p.h>

#include <algorithm>
#include <cmath>
#include <utility>

Q_LOGGING_CATEGORY(framesLog, "kumori.frames")

namespace kumori {

using namespace Qt::StringLiterals;

namespace {
struct Glyph {
    char16_t code;
    bool bold;
};
const QHash<QString, Glyph>& glyphs()
{
    static const QHash<QString, Glyph> all{
        {u"arrow-clockwise"_s, {0xe036, true}},
        {u"arrow-elbow-down-left"_s, {0xe044, true}},
        {u"arrow-fat-up"_s, {0xe52e, true}},
        {u"arrow-left"_s, {0xe058, true}},
        {u"arrow-square-out"_s, {0xe5de, true}},
        {u"arrows-clockwise"_s, {0xe094, true}},
        {u"arrows-out"_s, {0xe0a2, true}},
        {u"arrows-out-simple"_s, {0xe0a6, true}},
        {u"backspace"_s, {0xe0ae, true}},
        {u"bag"_s, {0xe0b0, false}},
        {u"bell"_s, {0xe0ce, false}},
        {u"bug"_s, {0xe5f4, false}},
        {u"caret-down"_s, {0xe136, true}},
        {u"caret-left"_s, {0xe138, true}},
        {u"caret-right"_s, {0xe13a, true}},
        {u"caret-up"_s, {0xe13c, true}},
        {u"caret-up-down"_s, {0xe140, true}},
        {u"check"_s, {0xe182, true}},
        {u"clock"_s, {0xe19a, false}},
        {u"copy"_s, {0xe1ca, true}},
        {u"cpu"_s, {0xe610, false}},
        {u"file-text"_s, {0xe23a, false}},
        {u"film-strip"_s, {0xe792, false}},
        {u"frame-corners"_s, {0xe626, true}},
        {u"game-controller"_s, {0xe26e, true}},
        {u"gauge"_s, {0xe628, false}},
        {u"globe"_s, {0xe288, false}},
        {u"heart"_s, {0xe2a8, true}},
        {u"heart-fill"_s, {0xe2a8, false}},
        {u"hourglass"_s, {0xe2b2, false}},
        {u"info"_s, {0xe2ce, true}},
        {u"keyboard"_s, {0xe2d8, true}},
        {u"lightning"_s, {0xe2de, true}},
        {u"list"_s, {0xe2f0, true}},
        {u"magnifying-glass"_s, {0xe30c, true}},
        {u"microphone"_s, {0xe326, false}},
        {u"microphone-slash"_s, {0xe328, false}},
        {u"minus"_s, {0xe32a, true}},
        {u"monitor"_s, {0xe32e, false}},
        {u"mouse"_s, {0xe33a, false}},
        {u"palette"_s, {0xe6c8, true}},
        {u"play"_s, {0xe3d0, false}},
        {u"plugs"_s, {0xeb56, false}},
        {u"plus"_s, {0xe3d4, true}},
        {u"power"_s, {0xe3da, false}},
        {u"sign-out"_s, {0xe42a, false}},
        {u"sign-out-bold"_s, {0xe42a, true}},
        {u"sliders"_s, {0xe432, false}},
        {u"sliders-horizontal"_s, {0xe434, true}},
        {u"sparkle"_s, {0xe6a2, false}},
        {u"speaker-high"_s, {0xe44a, true}},
        {u"speaker-slash"_s, {0xe45a, true}},
        {u"stack"_s, {0xe466, false}},
        {u"stop"_s, {0xe46c, false}},
        {u"storefront"_s, {0xe470, true}},
        {u"sun"_s, {0xe472, false}},
        {u"television"_s, {0xe754, false}},
        {u"text-aa"_s, {0xe6ee, true}},
        {u"upload-simple"_s, {0xe4c0, true}},
        {u"user-circle"_s, {0xe4c4, true}},
        {u"warning"_s, {0xe4e0, false}},
        {u"wifi-x"_s, {0xe4f4, false}},
        {u"monitor-play"_s, {0xe58c, true}},
        {u"stack-simple"_s, {0xe468, true}},
        {u"timer"_s, {0xe492, true}},
        {u"play-circle"_s, {0xe3d2, true}},
        {u"cursor-text"_s, {0xe7d8, true}},
        {u"chart-bar"_s, {0xe150, true}},
        {u"monitor-play-fill"_s, {0xe58c, false}},
        {u"speaker-high-fill"_s, {0xe44a, false}},
        {u"chart-bar-fill"_s, {0xe150, false}},
        {u"game-controller-fill"_s, {0xe26e, false}},
        {u"play-circle-fill"_s, {0xe3d2, false}},
        {u"stack-simple-fill"_s, {0xe468, false}},
        {u"x"_s, {0xe4f6, true}},
    };
    return all;
}
} // namespace

Shell::Shell() : m_model(&m_settings), m_player(&m_model, &m_settings, &m_pads)
{
    m_player.setInput(&m_input);
    m_player.setMenuKeys([this] { return m_shortcuts.keys(int(StreamAction::Menu)); });
    connect(&m_pads, &Pads::steered, &m_input, &StreamInput::steer);
    connect(&m_pads, &Pads::pointerChanged, &m_input, &StreamInput::setSteered);
    connect(&m_input, &StreamInput::shortcut, this, [this](StreamInput::Shortcut s) { emit shortcut(int(s)); });
    connect(&m_player, &Player::phaseChanged, this, &Shell::share);
    connect(&m_player, &Player::menuChanged, this, &Shell::share);
    connect(&m_player, &Player::linkChanged, this, &Shell::share);
    connect(&m_player, &Player::phaseChanged, this, &Shell::tellDiscord);
    connect(&m_player, &Player::queueOver, this, [this] {
        if (m_window && !m_window->isActive()) m_notice.show(m_window, m_player.game().title, u"Your turn has come. The game is starting"_s);
    });
    connect(&m_settings, &Settings::changed, this, &Shell::tellDiscord);
    m_idle.setSingleShot(true);
    m_idle.setInterval(60000);
    connect(&m_idle, &QTimer::timeout, this, &Shell::sleepIfIdle);
    m_idle.start();
    m_slowed.setSingleShot(true);
    m_slowed.setTimerType(Qt::PreciseTimer);
    m_slowed.setInterval(32);
    connect(&m_slowed, &QTimer::timeout, this, [this] {
        m_speed = 0;
        setRushing(false);
    });
    m_still.setSingleShot(true);
    m_still.setInterval(120);
    connect(&m_still, &QTimer::timeout, this, [this] {
        m_moving = false;
        emit movingChanged();
    });
    m_catchUp.setSingleShot(true);
    connect(&m_catchUp, &QTimer::timeout, this, &Shell::catchUp);
    const auto steer = [this] {
        m_input.setKeyboardGrab(m_settings.keyboardGrab());
        m_pads.setMenuHaptics(m_settings.menuHaptics());
        m_pads.setPointerSpeed(m_settings.mouseSpeed());
        m_pads.setFeel(m_settings.deadZone() / 100.0, m_settings.vibration() / 100.0);
        m_player.setLoudness();
    };
    connect(&m_settings, &Settings::changed, this, steer);
    steer();
    connect(&m_settings, &Settings::changed, this, [this] {
        if (Frames::reduced == m_settings.reduceMotion()) return;
        Frames::reduced = m_settings.reduceMotion();
        emit reducedChanged();
    });
    Frames::reduced = m_settings.reduceMotion();
    connect(&m_pads, &Pads::navigate, this, [this](int key, bool down, bool repeat) {
        if (!m_window) return;
        setMode(Mode::Pad);
        nudge();
        m_fromPad = true;
        QKeyEvent e(down ? QEvent::KeyPress : QEvent::KeyRelease, key, Qt::NoModifier, QString(), repeat);
        QCoreApplication::sendEvent(m_window, &e);
        m_fromPad = false;
    });
    connect(&m_pads, &Pads::scrolled, this, [this](double dy) {
        setMode(Mode::Pad);
        nudge();
        emit scrolled(dy);
    });
}

Shell* Shell::instance()
{
    static QPointer<Shell> shell = [] {
        auto* s = new Shell;
        s->setParent(QCoreApplication::instance());
        return s;
    }();
    return shell;
}

Shell* Shell::create(QQmlEngine*, QJSEngine*)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    for (QObject* o : std::initializer_list<QObject*>{instance()->model(), instance()->settings(), instance()->player(), instance()->pads(), instance()->shortcuts()}) QJSEngine::setObjectOwnership(o, QJSEngine::CppOwnership);
    return instance();
}

void Shell::setGraphics(bool software)
{
    if (m_rich == !software) return;
    m_rich = !software;
    emit richChanged();
}

QString Shell::version() const { return QCoreApplication::applicationVersion(); }
QString Shell::commit() const { return QStringLiteral(KUMORI_COMMIT); }
QString Shell::system() const { return QSysInfo::prettyProductName(); }

QString Shell::resolution() const
{
    const auto* s = m_window ? m_window->screen() : nullptr;
    if (!s) return u"Unavailable"_s;
    const QSize size = (QSizeF(s->size()) * s->devicePixelRatio()).toSize();
    return u"%1 \u00d7 %2"_s.arg(size.width()).arg(size.height());
}

QString Shell::refresh() const
{
    const auto* s = m_window ? m_window->screen() : nullptr;
    return s ? u"%1 Hz"_s.arg(QLocale().toString(s->refreshRate(), 'f', std::abs(s->refreshRate() - std::round(s->refreshRate())) < 0.05 ? 0 : 2)) : u"Unavailable"_s;
}

void Shell::attach(QQuickWindow* window)
{
    m_window = window;
    window->installEventFilter(this);
    m_input.attach(window);
    const auto screen = [this] {
        if (!m_window || !m_window->screen()) return;
        const auto* s = m_window->screen();
        Frames::shared().setRefresh(std::max(24.0, s->refreshRate()));
        m_player.setDisplay((QSizeF(s->size()) * s->devicePixelRatio()).toSize(), s->refreshRate());
        emit screenChanged();
    };
    connect(window, &QWindow::screenChanged, this, screen);
    screen();
    m_hdr = new HdrWindow(window);
    connect(m_hdr, &HdrWindow::changed, this, [this] {
        m_player.setDisplayHdr(m_hdr->lit());
        emit hdrChanged();
    });
    connect(window, &QWindow::visibilityChanged, this, &Shell::checkView);
    checkView();
    m_player.ads()->seen = [this] { return m_window && m_window->isExposed() && m_window->isVisible() && m_window->visibility() != QWindow::Minimized; };
    connect(window, &QQuickWindow::afterAnimating, this, [this] {
        if (m_return.on) m_return.moves = Frames::shared().state() == QAbstractAnimation::Running;
    });
    // These come from the render thread.
    connect(window, &QQuickWindow::beforeFrameBegin, this, [this] { reached(Between); }, Qt::DirectConnection);
    connect(window, &QQuickWindow::beforeRendering, this, [this] { reached(Sync); }, Qt::DirectConnection);
    connect(window, &QQuickWindow::afterRendering, this, [this] { reached(Draw); }, Qt::DirectConnection);
    connect(window, &QQuickWindow::frameSwapped, this, &Shell::swapped, Qt::DirectConnection);
    connect(window, &QWindow::activeChanged, this, [this] {
        checkView();
        m_player.setAway(m_window && !m_window->isActive());
        if (!m_window || !m_window->isActive()) return m_catchUp.stop();
        m_notice.close();
        // Nothing is on show yet that asking right away could disturb.
        if (!m_model.loaded()) return m_model.cameBack();
        m_putOff = 0;
        m_catchUp.start(1500);
    });
}

// What may have changed meanwhile is asked for once the player's first look round is over, because
// new rows for Home take longer than a frame. A stream asks for itself when it ends.
void Shell::catchUp()
{
    if (m_player.active()) return;
    if (!atRest() && ++m_putOff <= 5) return m_catchUp.start(500);
    m_model.cameBack();
}

// One line in the log for each return and each scroll: whether the frames came in time.
void Shell::watchReturn(qint64 away, bool hidden)
{
    if (away < 200 || !watch(m_player.phase() == Player::Phase::Live)) return;
    QTimer::singleShot(1500, this, [this, away, hidden] { report(u"back in %1 after %2 s%3"_s.arg(m_return.live ? u"a stream"_s : u"Kumori"_s).arg(double(away) / 1000, 0, 'f', 1).arg(hidden ? u" out of sight"_s : u""_s)); });
}

void Shell::watchScroll(bool on)
{
    if (!m_window || m_player.active()) return;
    if (on) {
        if (!m_return.on) m_scrolls = watch(false);
    } else if (std::exchange(m_scrolls, false)) {
        report(u"scrolled%1%2"_s.arg(m_window->visibility() == QWindow::FullScreen ? u""_s : u" in a window"_s, m_model.sessions().isEmpty() ? u""_s : u" with a game left running"_s));
    }
}

bool Shell::watch(bool live)
{
    if (m_return.on && !m_scrolls) return false;
    m_scrolls = false;
    // A game may run slower than was asked for, so its pictures are held to their own step.
    const double refresh = 1000 / std::max(24.0, m_window->screen() ? m_window->screen()->refreshRate() : 60);
    const double step = live ? std::max(refresh, m_player.feed()->stepMs()) : refresh;
    {
        std::scoped_lock hold(m_return.lock);
        m_return.last = m_return.at = {};
        m_return.parts = m_return.slowest = {};
        m_return.shown = m_player.feed()->presented();
        m_return.dropped = m_player.feed()->dropped();
        m_return.moved = false;
        m_return.frames = m_return.missed = 0;
        m_return.worst = m_return.worstAt = 0;
        m_return.worstParts = {};
        m_return.began = std::chrono::steady_clock::now();
    }
    m_return.live = live;
    m_return.moves = false;
    m_return.late = qint64(step * 1.5e6);
    m_return.on = true;
    return true;
}

void Shell::report(const QString& what)
{
    if (!m_return.on.exchange(false)) return;
    std::scoped_lock hold(m_return.lock);
    if (m_return.frames < 10) return;
    // Between frames it waits for the desktop to ask for one, or in a stream for a picture.
    static constexpr std::array names{"between frames", "sync", "drawing", "swap"};
    const auto slowest = std::ranges::max_element(m_return.slowest) - m_return.slowest.begin();
    const QString why = m_return.missed ? u", mostly %1"_s.arg(QLatin1StringView(names[std::size_t(slowest)])) : QString();
    const QString skipped = m_return.live ? u", %1 pictures skipped"_s.arg(m_player.feed()->dropped() - m_return.dropped) : QString();
    QStringList split;
    for (std::size_t i = 0; i < names.size(); ++i) split << u"%1 %2"_s.arg(QLatin1StringView(names[i])).arg(double(m_return.worstParts[i]) / 1e6, 0, 'f', 1);
    qCInfo(framesLog).noquote() << u"%1: worst gap %2 ms, %3 of %4 late%5%6 | the worst after %7 ms: %8"_s.arg(what).arg(double(m_return.worst) / 1e6, 0, 'f', 1).arg(m_return.missed).arg(m_return.frames).arg(why, skipped).arg(m_return.worstAt / 1000000).arg(split.join(u", "));
}

// On the render thread, at the end of each part of a frame.
void Shell::reached(Part part)
{
    if (!m_return.on) return;
    std::scoped_lock hold(m_return.lock);
    const auto now = std::chrono::steady_clock::now(), before = std::exchange(m_return.at, now);
    if (before != decltype(before){}) m_return.parts[part] += std::chrono::duration_cast<std::chrono::nanoseconds>(now - before).count();
}

// On the render thread, after each frame.
void Shell::swapped()
{
    if (!m_return.on) return;
    reached(Swap);
    std::scoped_lock hold(m_return.lock);
    // In a stream only a frame with a new picture counts. What is drawn over the game has frames of its own.
    if (const qint64 shown = m_player.feed()->presented(); m_return.live && std::exchange(m_return.shown, shown) == shown) return;
    const auto parts = std::exchange(m_return.parts, {});
    const auto now = std::chrono::steady_clock::now(), last = std::exchange(m_return.last, now);
    const bool moves = m_return.moves, moved = std::exchange(m_return.moved, moves);
    // Between two frames of a still page any time may pass.
    if (last == decltype(last){} || !(m_return.live || (moves && moved))) return;
    const qint64 gap = std::chrono::duration_cast<std::chrono::nanoseconds>(now - last).count();
    ++m_return.frames;
    if (gap >= m_return.late) {
        ++m_return.missed;
        for (std::size_t i = 0; i < parts.size(); ++i) m_return.slowest[i] += parts[i];
    }
    if (gap > m_return.worst) {
        m_return.worst = gap;
        m_return.worstAt = std::chrono::duration_cast<std::chrono::nanoseconds>(now - m_return.began).count();
        m_return.worstParts = parts;
    }
}

void Shell::checkView()
{
    const bool here = m_window && m_window->isActive() && m_window->isExposed()
                      && m_window->isVisible() && m_window->visibility() != QWindow::Minimized;
    // Away from when it is out of sight or not in front, and back as soon as it can be seen again.
    const bool exposed = m_window && m_window->isExposed();
    if (m_shown && !m_left.isValid() && (!exposed || (Frames::shared().inView() && !here))) m_left.start();
    else if (m_left.isValid() && (here || (exposed && m_hidden))) {
        watchReturn(m_left.elapsed(), m_hidden);
        m_left.invalidate();
    }
    m_shown = m_shown || exposed;
    m_hidden = !exposed;
    if (here == Frames::shared().inView()) return;
    Frames::shared().setInView(here);
    // Leave the background still until the player does something.
    if (!here) sleepIfIdle();
}

// Who has the mouse and keyboard: the game while its picture is up, Kumori otherwise.
void Shell::share()
{
    const bool live = m_player.phase() == Player::Phase::Live;
    m_input.setMenuOpen(m_player.menuOpen());
    m_input.setLink(live ? m_player.link() : nullptr);
    m_screen.keep(m_window, m_player.active() && m_player.phase() != Player::Phase::Ended);
    if (!live && m_window && m_mode != Mode::Mouse) m_window->setCursor(Qt::BlankCursor);
}

// From the first picture to the end of the stream, and through a reconnect in between.
void Shell::tellDiscord()
{
    const bool playing = m_player.playingSince().isValid() && m_player.active() && m_player.phase() != Player::Phase::Ended;
    if (playing && !m_demo && m_settings.discord()) m_discord.play(m_player.game(), m_player.playingSince());
    else m_discord.stop();
}

void Shell::placePicture(QQuickItem* item, const QRectF& picture, const QSize& size)
{
    if (item) m_input.setPicture(item->mapRectToScene(picture), size);
}

bool Shell::leaving()
{
    if (!m_player.active() && m_player.settled()) return true;
    connect(&m_player, &Player::quitReady, qApp, [] { QCoreApplication::exit(0); });
    if (m_window) m_window->hide();
    m_player.shutDown();
    return false;
}

void Shell::setMode(Mode m)
{
    if (m == m_mode) return;
    m_mode = m;
    m_pads.setLeading(m == Mode::Pad);
    // Out of the way while the keys or a controller steer. A stream looks after its own pointer.
    if (m_window && m_player.phase() != Player::Phase::Live) {
        if (m == Mode::Mouse) m_window->unsetCursor();
        else m_window->setCursor(Qt::BlankCursor);
    }
    emit modeChanged();
}

void Shell::setPointing(bool on)
{
    if (on == m_pointing) return;
    m_pointing = on;
    emit pointingChanged();
}

void Shell::setRushing(bool on)
{
    if (on == m_rushing) return;
    m_rushing = on;
    emit rushingChanged();
}

// Measured against the window, because a hand crosses a large one as quickly as a small one. It
// takes more to start rushing than to go on, so a steady hand does not flicker between the two.
void Shell::track(QPointF at)
{
    const double seconds = m_moved.isValid() ? double(m_moved.nsecsElapsed()) / 1e9 : 1;
    m_moved.start();
    const QPointF by = at - m_lastMouse;
    const double now = std::hypot(by.x(), by.y()) / std::max(1, m_window->width()) / std::max(seconds, 0.001);
    m_speed = seconds > 0.05 ? 0 : m_speed + (now - m_speed) * (1 - std::exp(-seconds / 0.012));
    setRushing(m_speed > (m_rushing ? 0.9 : 1.3));
    m_slowed.start();
    m_still.start();
    if (!m_moving) {
        m_moving = true;
        emit movingChanged();
    }
}

bool Shell::pointsAt(QQuickItem* item) const
{
    return item && m_window && item->contains(item->mapFromScene(m_window->mapFromGlobal(m_lastMouse)));
}

bool Shell::couch() const
{
    static const bool session = qgetenv("XDG_CURRENT_DESKTOP").toLower().contains("gamescope");
    if (session) return true;
    const auto* s = m_window ? m_window->screen() : nullptr;
    if (!s) return false;
    // From about 48 inches. The widest desk monitors are as broad, but far less tall.
    const QSizeF mm = s->physicalSize();
    // For one that does not say how large it is Qt makes a size up, from 100 dots an inch or 96. That made
    // a television of any with enough of them.
    for (const double dots : {96.0, 100.0})
        for (const double k : {1.0, s->devicePixelRatio()})
            if (std::abs(mm.width() - s->size().width() * k * 25.4 / dots) < 2) return false;
    return mm.width() >= 1050 && mm.height() >= 580;
}

void Shell::nudge()
{
    if (!Frames::shared().inView()) return;
    if (m_idle.remainingTime() < m_idle.interval() - 1000) m_idle.start();
    // The background stays still while the desktop is busy bringing the window back.
    if (!m_awake && !m_return.on) {
        m_awake = true;
        emit awakeChanged();
    }
}

bool Shell::atRest() const
{
    return !m_moving && Frames::shared().state() == QAbstractAnimation::Stopped;
}

void Shell::make(int ms)
{
    const auto* engine = m_window ? qmlEngine(m_window.data()) : nullptr;
    if (auto* c = engine ? engine->incubationController() : nullptr) c->incubateFor(ms);
}

void Shell::sleepIfIdle()
{
    if (!m_awake) return;
    m_awake = false;
    emit awakeChanged();
}

bool Shell::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != m_window) return QObject::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::Expose:
        checkView();
        break;
    case QEvent::UpdateRequest:
        // Whenever an item is made or changes places, Qt walks through all there are for windows inside
        // this one, to put them in order. There are none, and it took a third of the time of a scroll.
        QQuickWindowPrivate::get(m_window)->needsChildWindowStackingOrderUpdate = false;
        break;
    case QEvent::MouseMove: {
        // A pointer that lies still gets moves too, when something slides under it.
        const QPointF at = static_cast<QMouseEvent*>(event)->globalPosition();
        if ((at - m_lastMouse).manhattanLength() >= 2) {
            track(at);
            m_lastMouse = at;
            setMode(Mode::Mouse);
            setPointing(true);
            nudge();
        }
        break;
    }
    case QEvent::MouseButtonPress:
        m_shortcuts.stop();
        setMode(Mode::Mouse);
        setPointing(true);
        nudge();
        break;
    case QEvent::Wheel:
        setPointing(false);
        setMode(Mode::Mouse);
        nudge();
        break;
    case QEvent::ShortcutOverride:
        if (m_shortcuts.catching() >= 0) event->accept();
        break;
    case QEvent::KeyPress:
        if (m_shortcuts.catching() >= 0 && (!m_fromPad || static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
            && m_shortcuts.caught(*static_cast<QKeyEvent*>(event))) return true;
        // Tab goes the way Down does, inside whatever is on top, instead of through everything.
        if (const auto* k = static_cast<QKeyEvent*>(event); !m_fromPad && (k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab) && !(k->modifiers() & ~Qt::ShiftModifier)) {
            setMode(Mode::Keys);
            nudge();
            QKeyEvent on(QEvent::KeyPress, k->key() == Qt::Key_Tab ? Qt::Key_Down : Qt::Key_Up, Qt::NoModifier);
            m_tabbing = true;
            QCoreApplication::sendEvent(m_window, &on);
            m_tabbing = false;
            return true;
        }
        if (!m_fromPad) {
            const int key = static_cast<QKeyEvent*>(event)->key();
            const bool steers = key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down
                || key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_PageUp || key == Qt::Key_PageDown;
            if (steers) setMode(Mode::Keys);
            nudge();
        }
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

// ---- Moving focus ----

static void collect(QQuickItem* from, std::vector<QQuickItem*>& out, bool faded = false)
{
    for (QQuickItem* child : from->childItems()) {
        if (!child->isVisible() || !child->isEnabled() || (!faded && child->opacity() < 0.01)) continue;
        if (child->activeFocusOnTab()) {
            out.push_back(child);
            continue; // a row that takes focus as a whole looks after what is in it
        }
        collect(child, out, faded);
    }
}

static QRectF onScreen(const QQuickItem* i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); }

static void land(QQuickItem* item, const QRectF& from, int key)
{
    QVariant taken;
    // A row picks its own tile, the one nearest to where focus came from.
    if (item->metaObject()->indexOfMethod("landFrom(QVariant,QVariant)") >= 0) {
        QMetaObject::invokeMethod(item, "landFrom", Q_RETURN_ARG(QVariant, taken), Q_ARG(QVariant, from.left()), Q_ARG(QVariant, key));
        if (taken.toBool()) return;
    }
    item->forceActiveFocus(Qt::OtherFocusReason);
}

bool Shell::enter(QQuickItem* scope)
{
    if (!scope) return false;
    std::vector<QQuickItem*> all;
    collect(scope, all);
    // A panel that is about to fade in is still clear.
    if (all.empty()) collect(scope, all, true);
    if (all.empty()) return false;
    for (auto* i : all) {
        if (!i->property("landing").toBool()) continue;
        land(i, {}, Qt::Key_Down);
        return true;
    }
    land(all.front(), {}, Qt::Key_Down);
    return true;
}

bool Shell::move(QQuickItem* scope, int key)
{
    if (!scope || !scope->window()) return false;
    QQuickItem* now = scope->window()->activeFocusItem();
    std::vector<QQuickItem*> all;
    collect(scope, all);
    // Whatever the focused thing sits in counts as where focus is.
    QQuickItem* holder = now;
    while (holder && std::find(all.begin(), all.end(), holder) == all.end()) holder = holder->parentItem();
    // Focus was scrolled out of sight with the mouse, or what had it is gone: carry on from what
    // the player is looking at.
    const QRectF window(QPointF(0, 0), QSizeF(scope->window()->size()));
    if (!holder || !window.intersects(onScreen(holder))) {
        QQuickItem* top = nullptr;
        for (auto* i : all) {
            const QRectF r = onScreen(i);
            if (r.top() < window.height() * 0.08 || r.bottom() > window.height()) continue;
            if (!top || r.top() < onScreen(top).top() - 4) top = i;
        }
        if (!top) return enter(scope);
        land(top, onScreen(top), Qt::Key_Down);
        return true;
    }
    const QRectF from = onScreen(now && now != scope ? now : holder);
    const QRectF row = onScreen(holder);
    const bool across = key == Qt::Key_Left || key == Qt::Key_Right;
    QQuickItem* best = nullptr;
    double least = 1e18;
    for (auto* i : all) {
        if (i == holder) continue;
        const QRectF r = onScreen(i);
        double ahead = 0, aside = 0;
        switch (key) {
        case Qt::Key_Left: ahead = from.left() - r.right(); break;
        case Qt::Key_Right: ahead = r.left() - from.right(); break;
        case Qt::Key_Up: ahead = row.top() - r.bottom(); break;
        case Qt::Key_Down: ahead = r.top() - row.bottom(); break;
        default: return false;
        }
        // Lifted things reach a little over their neighbours.
        const double slack = 0.5 * std::min(across ? r.width() : r.height(), across ? from.width() : row.height());
        if (ahead < -slack) continue;
        if (across) aside = std::max({0.0, r.top() - from.bottom(), from.top() - r.bottom()});
        else aside = std::max({0.0, r.left() - from.right(), from.left() - r.right()});
        // Sideways, only what is level with it.
        if (across && aside > from.height() * 0.5) continue;
        const double centre = across ? std::abs(r.center().y() - from.center().y()) : std::abs(r.left() - from.left());
        const double cost = std::max(0.0, ahead) + aside * 2 + centre * 0.05;
        if (cost < least) least = cost, best = i;
    }
    // Buttons that stand side by side, as in a dialog, may have nothing under them. Tab goes along their
    // row then, and never to anything but another button of it.
    if (!best && m_tabbing && !across && holder->property("abreast").toBool()) {
        for (auto* i : all) {
            if (i == holder || i->parentItem() != holder->parentItem() || !i->property("abreast").toBool()) continue;
            const QRectF r = onScreen(i);
            const double way = (key == Qt::Key_Down ? 1 : -1) * (r.center().x() - row.center().x());
            if (std::abs(r.center().y() - row.center().y()) < row.height() * 0.5 && way > 0 && way < least) least = way, best = i;
        }
    }
    if (!best) return false;
    // Entering a group from outside lands on the part of it that is in use.
    if (!across) {
        for (auto* i : all) {
            if (i == best || !i->property("landing").toBool() || holder->parentItem() == best->parentItem()) continue;
            if (i->parentItem() == best->parentItem() && std::abs(onScreen(i).center().y() - onScreen(best).center().y()) < 4) best = i;
        }
    }
    land(best, from, key);
    return true;
}

void Shell::still()
{
    if (!m_moving) return;
    m_moving = false;
    emit movingChanged();
}

void Shell::openLink(const QUrl& url) { QDesktopServices::openUrl(url); }
void Shell::copy(const QString& text) { QGuiApplication::clipboard()->setText(text); }
void Shell::lendClipboard([[maybe_unused]] QObject* screen)
{
#ifdef Q_OS_LINUX
    if (auto* c = qobject_cast<QWaylandCompositor*>(screen)) c->overrideSelection(QGuiApplication::clipboard()->mimeData());
#endif
}

QString Shell::icon(const QString& name) const { return QString(QChar(glyphs().value(name, {u' ', false}).code)); }
QString Shell::iconFont(const QString& name) const { return glyphs().value(name, {u' ', false}).bold ? u"Kumori Icons Bold"_s : u"Kumori Icons Fill"_s; }

} // namespace kumori
