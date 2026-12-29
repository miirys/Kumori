#include "app/StoreSignIn.h"

#include "gfn/Stores.h"

#include <QTcpSocket>
#include <QUrl>

namespace kumori {

static constexpr int Longest = 16384;

StoreSignIn::StoreSignIn(QString store, QObject* parent, std::chrono::milliseconds patience) : QObject(parent), m_store(std::move(store))
{
    m_server.setMaxPendingConnections(8);
    m_patience.setSingleShot(true);
    m_patience.setInterval(patience);
    connect(&m_patience, &QTimer::timeout, this, [this] {
        m_server.close();
        emit tooLate();
    });
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (auto* s = m_server.nextPendingConnection()) {
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, this, [this, s] { answer(s); });
            QTimer::singleShot(5000, s, &QTcpSocket::abort);
        }
    });
}

bool StoreSignIn::listen(const QList<quint16>& ports)
{
    for (const auto p : ports) {
        if (!m_server.listen(QHostAddress::LocalHost, p)) continue;
        m_patience.start();
        return true;
    }
    return false;
}

void StoreSignIn::answer(QTcpSocket* s)
{
    const QByteArray so_far = s->peek(Longest);
    if (!so_far.contains("\r\n\r\n")) {
        if (so_far.size() >= Longest) s->abort();
        return;
    }
    s->readAll();
    const auto r = m_server.isListening() ? stores::returned(so_far, m_store) : stores::Return();
    if (r.meant) s->write("HTTP/1.1 302 Found\r\nLocation: " + stores::closingPage(m_store, r.failed).toEncoded() + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    else s->write("HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n");
    // Out at once: whoever hears of it may take this down, and the socket with it.
    s->flush();
    s->disconnectFromHost();
    if (!r.meant) return;
    m_server.close();
    m_patience.stop();
    emit done(!r.failed);
}

} // namespace kumori
