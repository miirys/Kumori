#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"
#include "ui/Images.h"
#include "ui/Shell.h"
#include "ui/StreamPicture.h"
#ifdef Q_OS_LINUX
#include "ui/OneWindow.h"
#endif

#include <QCommandLineParser>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QTime>
#include <QTimer>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

#ifdef Q_OS_WIN
#include <QStyleHints>

#include <windows.h>
#include <dwmapi.h>
#include <shobjidl.h>
#endif
#ifdef Q_OS_LINUX
#include <malloc.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#undef None
#undef Bool
#undef Status
#endif

using namespace Qt::StringLiterals;

// A made-up stream in one of its states.
static void showStream(kumori::Shell* shell, const QStringList& page)
{
    const QString state = page.value(1);
    using Phase = kumori::Player::Phase;
    auto* p = shell->player();
    const kumori::Game g = shell->model()->hero();
    kumori::StreamStats s;
    s.width = page.contains(u"wide"_s) ? 3440 : 2560, s.height = 1440, s.targetFps = 120;
    if (state == u"queue") p->showFixture(Phase::Queued, {}, 14, g, {}, false);
    else if (state == u"ad") {
        // The rest of the page's name is a film to play, such as tests/ad.mp4.
        p->showFixture(Phase::Queued, {}, 14, g, {}, false);
        QFile film(page.mid(2).join(u'/'));
        if (film.open(QIODevice::ReadOnly)) p->ads()->play(u"ad"_s, film.readAll());
    } else if (state == u"ended") p->showFixture(Phase::Ended, u"No input for 30 minutes"_s, 0, g, s, false);
    else if (state == u"failed") p->showFixture(Phase::Ended, u"The rig stopped answering. Check your network and try again."_s, 0, g, s, true);
    else if (state == u"taken") p->showFixture(Phase::Ended, u"The session was taken over by another device."_s, 0, g, s, true, true);
    else if (state == u"start") {
        // A whole start, with the times of a real one.
        p->showFixture(Phase::Starting, u"Preparing your rig"_s, 0, g, {}, false);
        s.fps = s.shownFps = 119.6;
        QTimer::singleShot(8000, p, [p, g] { p->showFixture(Phase::Connecting, u"Connecting to the rig"_s, 0, g, {}, false); });
        QTimer::singleShot(10400, p, [p, g, s] { p->showFixture(Phase::Live, {}, 0, g, s, false); });
    } else if (state == u"waiting") p->showFixture(Phase::Starting, u"Preparing your rig"_s, 0, g, {}, false);
    else {
        s.fps = s.shownFps = 119.6, s.decodedFps = 120, s.refreshHz = 120, s.rttMs = 14, s.jitterMs = 0.8, s.decodeMs = 2.4, s.mbps = 48.2, s.lossPct = 0.02;
        s.framesDropped = 3, s.packetsLost = 12, s.codec = u"AV1"_s, s.decoder = u"Hardware"_s, s.transport = u"Native"_s, s.audio = u"Stereo"_s;
        s.ageMs = 5.1, s.longestMs = 9.4, s.bits = 10;
        // Pictures that nobody sees, for the graph of how they follow each other.
        p->feed()->setPace(s.targetFps, s.refreshHz);
        auto* pictures = new QTimer(p);
        pictures->setTimerType(Qt::PreciseTimer);
        QObject::connect(pictures, &QTimer::timeout, p, [p] { p->feed()->shown(); });
        pictures->start(1000 / s.targetFps);
        p->showFixture(Phase::Live, {}, 0, g, s, false);
        if (state == u"menu" || state == u"overlay") p->setMenuOpen(true);
        if (state == u"idle") p->showFixtureWarning(42, {});
        if (state == u"behind") p->showFixtureWarning(-1, u"Only 74 of 120 fps is arriving, so the game, the rig or your connection may be slow"_s);
        if (state == u"notice") QTimer::singleShot(600, p, [p] { emit p->notice(u"1 h of playtime left this month"_s); });
    }
}

// An app started from a menu has nobody to show its messages to, so they go to a file as well as to
// the terminal. The run before this one is kept beside it.
static FILE* logFile = nullptr;
static void keepLog(QtMsgType type, const QMessageLogContext& context, const QString& text)
{
    // What was found out about the computer's hardware is nobody's to read by accident.
    static constexpr const char* unkept[] = {"kumori.hardware", "kumori.picture", "kumori.decode"};
    const bool keep = !context.category || std::ranges::none_of(unkept, [&](const char* c) { return std::string_view(context.category).starts_with(c); });
    const QByteArray line = QTime::currentTime().toString(u"HH:mm:ss.zzz "_s).toLatin1() + qFormatLogMessage(type, context, text).toUtf8() + '\n';
    for (FILE* to : {logFile, stderr}) {
        if (!to || (to == logFile && !keep)) continue;
        std::fwrite(line.constData(), 1, std::size_t(line.size()), to);
        std::fflush(to);
    }
}
static void openLog()
{
    const QDir folder(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    folder.mkpath(u"."_s);
    const QString now = folder.filePath(u"log.txt"_s), before = folder.filePath(u"log-before.txt"_s);
    QFile::remove(before);
    QFile::rename(now, before);
#ifdef Q_OS_WIN
    logFile = _wfopen(QDir::toNativeSeparators(now).toStdWString().c_str(), L"wb");
#else
    logFile = std::fopen(QFile::encodeName(now).constData(), "wb");
#endif
    qInstallMessageHandler(keepLog);
}

#ifdef Q_OS_WIN
// One Kumori at a time, as two would take the same stream from each other. The one that is open
// comes to the front. The installer looks for the name as well.
static constexpr const wchar_t* Here = L"app.kumori.Kumori";
static bool alreadyOpen()
{
    CreateMutexW(nullptr, FALSE, Here); // goes away with the process
    if (GetLastError() != ERROR_ALREADY_EXISTS) return false;
    EnumWindows([](HWND w, LPARAM) -> BOOL {
        if (!GetPropW(w, Here)) return TRUE;
        if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
        SetForegroundWindow(w);
        return FALSE;
    }, 0);
    return true;
}

// A title bar that belongs to the app: as dark as what is under it. Windows 10 knows only dark.
static void dress(QWindow* window)
{
    const HWND w = reinterpret_cast<HWND>(window->winId());
    const COLORREF behind = RGB(8, 8, 8);
    DwmSetWindowAttribute(w, 35 /* DWMWA_CAPTION_COLOR */, &behind, sizeof behind);
    DwmSetWindowAttribute(w, 34 /* DWMWA_BORDER_COLOR */, &behind, sizeof behind);
    SetPropW(w, Here, HANDLE(1));
}
#endif

#ifdef Q_OS_LINUX
// The same on X11, for the desktops that listen to it.
static void dress(QWindow* window)
{
    if (const auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
        Display* d = x11->display();
        XChangeProperty(d, window->winId(), XInternAtom(d, "_GTK_THEME_VARIANT", False), XInternAtom(d, "UTF8_STRING", False), 8, PropModeReplace, reinterpret_cast<const unsigned char*>("dark"), 4);
        XFlush(d);
    }
}
#endif

int main(int argc, char** argv)
{
    // Qt first puts a picture into one large shared texture, and the glass and the cards, which read
    // smaller and smaller copies of it, then have it copied out again. Straight into its own is quicker,
    // and the shared one, 32 MB for a window of 1440 lines, is never made.
    if (!qEnvironmentVariableIsSet("QSG_ATLAS_SIZE_LIMIT")) qputenv("QSG_ATLAS_SIZE_LIMIT", "0");
#ifdef __GLIBC__
    // Decoded pictures go back to the system when they are let go. By itself the C library starts to
    // keep them among everything else after the first few, and the gaps are never closed.
    mallopt(M_MMAP_THRESHOLD, 256 * 1024);
    mallopt(M_TRIM_THRESHOLD, 16 * 1024 * 1024);
#endif
#ifdef Q_OS_WIN
    // Run from a terminal, answers go there.
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        if (!GetStdHandle(STD_OUTPUT_HANDLE)) std::freopen("CONOUT$", "w", stdout);
        if (!GetStdHandle(STD_ERROR_HANDLE)) std::freopen("CONOUT$", "w", stderr);
    }
    if (std::none_of(argv, argv + argc, [](const char* a) { return !std::strncmp(a, "--fixtures", 10); }) && alreadyOpen()) return 0;
    SetCurrentProcessExplicitAppUserModelID(L"app.kumori.Kumori");
    // One frame waiting at most, as below for OpenGL. And a picture that arrives is drawn at once:
    // Qt would let it wait for the screen's next refresh, and only then draw it for the one after.
    for (const auto& [name, value] : {std::pair{"QT_D3D_MAX_FRAME_LATENCY", "1"}, {"QT_D3D_NO_VBLANK_THREAD", "1"}, {"QT_QPA_UPDATE_IDLE_TIME", "0"}})
        if (!qEnvironmentVariableIsSet(name)) qputenv(name, value);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#endif
#ifdef Q_OS_LINUX
    // Decoded pictures are imported through EGL, so X11 needs it as well. Wayland always has it.
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    // On X11 Qt lets 5 ms pass before each redraw it is asked for, which every new picture would
    // wait out. The screen's own pace holds drawing back enough.
    if (!qEnvironmentVariableIsSet("QT_QPA_UPDATE_IDLE_TIME")) qputenv("QT_QPA_UPDATE_IDLE_TIME", "0");
    // Words are smoothed in grey. In colour they get blue and orange edges on any panel whose stripes
    // are not red, green, blue in a row, as on an OLED, and over glass on every panel.
    if (!qEnvironmentVariableIsSet("QSG_DISTANCEFIELD_ANTIALIASING")) qputenv("QSG_DISTANCEFIELD_ANTIALIASING", "gray");
    // For desktops that leave the title bar to the app, as GNOME does. The other one Qt has draws a
    // shadow, which turns solid black in a window of ten bits.
    if (!qEnvironmentVariableIsSet("QT_WAYLAND_DECORATION")) qputenv("QT_WAYLAND_DECORATION", "bradient");
    // A picture on the graphics card needs no second copy here. Windows keeps it, for when a driver
    // starts over and everything has to be brought to the card again.
    if (!qEnvironmentVariableIsSet("QSG_TRANSIENT_IMAGES")) qputenv("QSG_TRANSIENT_IMAGES", "1");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QGuiApplication::setApplicationName(u"kumori"_s);
    QGuiApplication::setOrganizationName(u"kumori"_s);
    QGuiApplication::setApplicationVersion(QStringLiteral(KUMORI_VERSION));
    QGuiApplication::setDesktopFileName(u"app.kumori.Kumori"_s);
#ifdef Q_OS_WIN
    openLog();
#endif

    // One frame waiting at most, so what is on screen is the newest there is.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    format.setSwapInterval(1);
    // Ten bits where the screen takes them. Dark skies and shades fall into bands with eight.
    if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) {
        format.setRedBufferSize(10);
        format.setGreenBufferSize(10);
        format.setBlueBufferSize(10);
    }
    QSurfaceFormat::setDefaultFormat(format);

    QGuiApplication app(argc, argv);
#ifdef Q_OS_WIN
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
#endif
#ifdef Q_OS_LINUX
    QPalette dark(QColor(8, 8, 8)); // a title bar drawn here is as dark as what is under it, on a light desktop too
    dark.setColor(QPalette::Disabled, QPalette::WindowText, QColor(154, 154, 154));
    QGuiApplication::setPalette(dark);
#endif
    QGuiApplication::setWindowIcon(QIcon(u":/assets/icon.png"_s));
    for (const QString& f : QDir(u":/assets/fonts"_s).entryList({u"*.ttf"_s})) QFontDatabase::addApplicationFont(u":/assets/fonts/"_s + f);
    QFont font(u"Kumori Text"_s);
    font.setHintingPreference(QFont::PreferNoHinting);
    QGuiApplication::setFont(font);

    QCommandLineParser options;
    options.addHelpOption();
    options.addVersionOption();
    const QCommandLineOption fixtures(u"fixtures"_s, u"Show made-up games, without an account or the network."_s, u"state"_s);
    const QCommandLineOption page(u"page"_s, u"With --fixtures: the page to open."_s, u"page"_s);
    const QCommandLineOption windowed(u"windowed"_s, u"Start in a window."_s, u"size"_s, u""_s);
    options.addOptions({fixtures, page, windowed});
    options.process(app);

#ifdef Q_OS_LINUX
    kumori::OneWindow one;
    if (!options.isSet(fixtures) && one.handOver()) return 0;
    if (!options.isSet(fixtures)) openLog(); // not before, or a second start would clear the first one's
#endif

    auto* shell = kumori::Shell::instance();
    shell->setStartPage(options.value(page));
    shell->setWindowed(options.value(windowed));
    if (options.isSet(fixtures)) {
        shell->setDemo();
        const auto parts = options.value(page).split(u'/');
        const bool opening = parts.first() == u"splash";
        shell->model()->useFixtures(opening ? u"splash"_s : options.value(fixtures));
        if (opening && parts.value(1) == u"quick") QTimer::singleShot(1000, shell, [shell, state = options.value(fixtures)] { shell->model()->useFixtures(state); });
    }
    QGuiApplication::setQuitOnLastWindowClosed(false);

    QQmlApplicationEngine engine;
    kumori::installImages(&engine);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app, [&](QObject* made) {
        auto* window = qobject_cast<QQuickWindow*>(made);
        if (!window) return;
        shell->attach(window);
        dress(window);
#ifdef Q_OS_LINUX
        one.setWindow(window);
#endif
        QObject::connect(window, &QQuickWindow::sceneGraphInitialized, window, [window, shell] {
            const auto g = kumori::StreamPicture::describe(window);
            kumori::hardware::look();
            QMetaObject::invokeMethod(shell, [shell, g] { shell->setGraphics(g.software); }, Qt::QueuedConnection);
        }, Qt::DirectConnection);
    });
    engine.loadFromModule("Kumori", "Main");
    if (!options.isSet(fixtures)) shell->model()->start();
    else if (const auto parts = options.value(page).split(u'/'); parts.first() == u"stream") showStream(shell, parts);
    const int code = QGuiApplication::exec();
    qInfo("quit"); // a log without this line is from a run that crashed or was ended from outside
    return code;
}
