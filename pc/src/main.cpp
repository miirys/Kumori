#include "stream/media/Hardware.h"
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
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSurfaceFormat>
#include <QTimer>

using namespace Qt::StringLiterals;

// A made-up stream in one of its states.
static void showStream(kumori::Shell* shell, const QString& state)
{
    using Phase = kumori::Player::Phase;
    auto* p = shell->player();
    const kumori::Game g = shell->model()->hero();
    kumori::StreamStats s;
    s.width = 2560, s.height = 1440, s.targetFps = 120;
    if (state == u"queue") p->showFixture(Phase::Queued, {}, 14, g, {}, false);
    else if (state == u"ended") p->showFixture(Phase::Ended, u"No input for 30 minutes"_s, 0, g, s, false);
    else if (state == u"failed") p->showFixture(Phase::Ended, u"The rig stopped answering. Check your network and try again."_s, 0, g, s, true);
    else if (state == u"waiting") p->showFixture(Phase::Starting, u"Preparing your rig"_s, 0, g, {}, false);
    else {
        s.fps = s.shownFps = 119.6, s.decodedFps = 120, s.refreshHz = 120, s.rttMs = 14, s.jitterMs = 0.8, s.decodeMs = 2.4, s.mbps = 48.2, s.lossPct = 0.02;
        s.framesDropped = 3, s.packetsLost = 12, s.codec = u"AV1"_s, s.decoder = u"Hardware"_s, s.transport = u"Native"_s, s.audio = u"Stereo"_s;
        p->showFixture(Phase::Live, {}, 0, g, s, false);
        if (state == u"menu") p->setMenuOpen(true);
        if (state == u"idle") p->showFixtureWarning(42, {});
        if (state == u"behind") p->showFixtureWarning(-1, u"Only 74 of 120 fps is arriving, so your connection or the rig may be slow"_s);
        if (state == u"notice") QTimer::singleShot(600, p, [p] { emit p->notice(u"1 h of playtime left this month"_s); });
    }
}

int main(int argc, char** argv)
{
#ifdef Q_OS_LINUX
    // Decoded pictures are imported through EGL, so X11 needs it as well. Wayland always has it.
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    // On X11 Qt lets 5 ms pass before each redraw it is asked for, which every new picture would
    // wait out. The screen's own pace holds drawing back enough.
    if (!qEnvironmentVariableIsSet("QT_QPA_UPDATE_IDLE_TIME")) qputenv("QT_QPA_UPDATE_IDLE_TIME", "0");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QGuiApplication::setApplicationName(u"kumori"_s);
    QGuiApplication::setOrganizationName(u"kumori"_s);
    QGuiApplication::setApplicationVersion(QStringLiteral(KUMORI_VERSION));
    QGuiApplication::setDesktopFileName(u"app.kumori.Kumori"_s);

    // One frame waiting at most, so what is on screen is the newest there is.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    format.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(format);

    QGuiApplication app(argc, argv);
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
#endif

    auto* shell = kumori::Shell::instance();
    shell->setStartPage(options.value(page));
    shell->setWindowed(options.value(windowed));
    if (options.isSet(fixtures)) {
        shell->setDemo();
        shell->model()->useFixtures(options.value(fixtures));
    }
    QGuiApplication::setQuitOnLastWindowClosed(false);

    QQmlApplicationEngine engine;
    kumori::installImages(&engine);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app, [&](QObject* made) {
        auto* window = qobject_cast<QQuickWindow*>(made);
        if (!window) return;
        shell->attach(window);
#ifdef Q_OS_LINUX
        one.setWindow(window);
#endif
        QObject::connect(window, &QQuickWindow::sceneGraphInitialized, window, [window, shell] {
            const auto g = kumori::StreamPicture::describe(window);
            kumori::hardware::look();
            QMetaObject::invokeMethod(shell, [shell, g] { shell->setGraphics(g.name, g.software); }, Qt::QueuedConnection);
        }, Qt::DirectConnection);
    });
    engine.loadFromModule("Kumori", "Main");
    if (!options.isSet(fixtures)) shell->model()->start();
    else if (const auto parts = options.value(page).split(u'/'); parts.first() == u"stream") showStream(shell, parts.value(1));
    return QGuiApplication::exec();
}
