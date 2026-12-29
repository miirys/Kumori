#include "ui/OneWindow.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QWindow>

namespace kumori {

using namespace Qt::StringLiterals;

static const QString service = u"app.kumori.KumoriPreview"_s, path = u"/app/kumori/Kumori"_s;

bool OneWindow::handOver()
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    bus.registerObject(path, this, QDBusConnection::ExportScriptableSlots);
    const auto got = bus.interface()->registerService(service, QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
    if (!got.isValid() || got.value() != QDBusConnectionInterface::ServiceNotRegistered) return false;
    // The token shows the compositor that the player asked for this, so it lets the window come up.
    QVariantMap platform;
    if (const auto token = qEnvironmentVariable("XDG_ACTIVATION_TOKEN"); !token.isEmpty()) platform[u"activation-token"_s] = token;
    if (const auto id = qEnvironmentVariable("DESKTOP_STARTUP_ID"); !id.isEmpty()) platform[u"desktop-startup-id"_s] = id;
    auto call = QDBusMessage::createMethodCall(service, path, u"org.freedesktop.Application"_s, u"Activate"_s);
    call << platform;
    return bus.call(call, QDBus::Block, 2000).type() == QDBusMessage::ReplyMessage;
}

void OneWindow::Activate(const QVariantMap& platform)
{
    if (!m_window) return;
    if (const auto token = platform.value(u"activation-token"_s).toString(); !token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized);
    m_window->raise();
    m_window->requestActivate();
}

void OneWindow::Open(const QStringList&, const QVariantMap& platform) { Activate(platform); }
void OneWindow::ActivateAction(const QString&, const QVariantList&, const QVariantMap& platform) { Activate(platform); }

} // namespace kumori
