#include "ui/Notice.h"

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

namespace kumori {

using namespace Qt::StringLiterals;

#ifdef Q_OS_LINUX
static const QString service = u"org.freedesktop.Notifications"_s, path = u"/org/freedesktop/Notifications"_s;
#endif

void Notice::show(QWindow* window, const QString& title, const QString& text)
{
    if (!window) return;
    m_window = window;
    window->alert(0); // until it is looked at
#ifdef Q_OS_LINUX
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    if (!m_listening) {
        m_listening = true;
        bus.connect(service, path, service, u"ActionInvoked"_s, this, SLOT(clicked(uint,QString)));
        bus.connect(service, path, service, u"ActivationToken"_s, this, SLOT(allowed(uint,QString)));
    }
    auto call = QDBusMessage::createMethodCall(service, path, service, u"Notify"_s);
    call << u"Kumori"_s << m_id << u"app.kumori.KumoriPreview"_s << title << text.toHtmlEscaped() << QStringList{u"default"_s, u"Open Kumori"_s}
         << QVariantMap{{u"desktop-entry"_s, u"app.kumori.KumoriPreview"_s}} << -1;
    auto* w = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        const QDBusPendingReply<uint> r = *w;
        if (!r.isError()) m_id = r.value();
        w->deleteLater();
    });
#else
    Q_UNUSED(title)
    Q_UNUSED(text)
#endif
}

void Notice::close()
{
#ifdef Q_OS_LINUX
    if (!m_id) return;
    auto call = QDBusMessage::createMethodCall(service, path, service, u"CloseNotification"_s);
    call << m_id;
    QDBusConnection::sessionBus().asyncCall(call);
    m_id = 0;
#endif
}

void Notice::allowed(uint id, const QString& token)
{
    if (id == m_id && !token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
}

void Notice::clicked(uint id, const QString&)
{
    if (id != m_id || !m_window) return;
    m_window->setWindowStates(m_window->windowStates() & ~Qt::WindowMinimized);
    m_window->raise();
    m_window->requestActivate();
}

} // namespace kumori
