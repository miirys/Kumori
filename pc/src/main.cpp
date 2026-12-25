#include "stream/media/Hardware.h"
#include "ui/Images.h"
#include "ui/Shell.h"
#include "ui/StreamPicture.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSurfaceFormat>

using namespace Qt::StringLiterals;

int main(int argc, char** argv)
{
#ifdef Q_OS_LINUX
    // Decoded pictures are imported through EGL, so X11 needs it as well. Wayland always has it.
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QGuiApplication::setApplicationName(u"kumori"_s);
    QGuiApplication::setOrganizationName(u"kumori"_s);
    QGuiApplication::setApplicationDisplayName(u"Kumori"_s);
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

    auto* shell = kumori::Shell::instance();
    shell->setStartPage(options.value(page));
    shell->setWindowed(options.value(windowed));
    if (options.isSet(fixtures)) shell->model()->useFixtures(options.value(fixtures));

    QQmlApplicationEngine engine;
    kumori::installImages(&engine);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app, [shell](QObject* made) {
        auto* window = qobject_cast<QQuickWindow*>(made);
        if (!window) return;
        shell->attach(window);
        QObject::connect(window, &QQuickWindow::sceneGraphInitialized, window, [window] { kumori::StreamPicture::describe(window); }, Qt::DirectConnection);
    });
    engine.loadFromModule("Kumori", "Main");
    if (!options.isSet(fixtures)) shell->model()->start();
    return QGuiApplication::exec();
}
