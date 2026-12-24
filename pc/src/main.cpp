#include <QGuiApplication>
#include <QQmlApplicationEngine>

int main(int argc, char** argv)
{
    // Video frames are imported through EGL, so X11 needs it as well (Wayland always has it).
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    QGuiApplication::setApplicationName(QStringLiteral("kumori"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Kumori"));
    QGuiApplication::setDesktopFileName(QStringLiteral("app.kumori.Kumori"));
    QGuiApplication app(argc, argv);
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Kumori", "Main");
    return app.exec();
}
