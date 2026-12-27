#pragma once

#include <QElapsedTimer>
#include <QFuture>
#include <QHostAddress>
#include <QMap>
#include <QObject>
#include <QPromise>
#include <QTimer>
#include <QWebSocket>

#include <optional>

namespace kumori {

class RtspsError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The control connection of the native route: RTSP messages in a WebSocket.
class Rtsps : public QObject {
    Q_OBJECT

public:
    struct Answer {
        int code = 0;
        QMap<QByteArray, QByteArray> headers; // names in lower case
        QByteArray body;
    };
    using Headers = QList<std::pair<QByteArray, QByteArray>>;

    explicit Rtsps(QObject* parent = nullptr);
    ~Rtsps() override;

    // Both fail with an RtspsError. One request at a time.
    QFuture<void> open(const QUrl& endpoint, const QString& session);
    QFuture<Answer> ask(const QByteArray& method, const QByteArray& address, const Headers& headers, const QByteArray& body = {}, int ms = 20000);

    // The rig closes a connection nobody uses. Asking every other second keeps it, and shows how
    // long the way there and back takes.
    void keepAlive(const QByteArray& address, const Headers& headers);
    double rttMs() const { return m_rtt; }
    // Tells the rig it is over without waiting for the answer: for when Kumori is closing.
    void sayAndLeave(const QByteArray& method, const QByteArray& address, const Headers& headers);
    // The rig closed the connection, or it broke, after the stream had begun.
    bool lost() const { return m_lost; }
    void stop();
    QHostAddress localAddress() const { return m_socket.localAddress(); }
    QHostAddress peerAddress() const { return m_socket.peerAddress(); }

private:
    void write(const QByteArray& method, const QByteArray& address, const Headers& headers, const QByteArray& body);
    void read(const QByteArray& chunk);
    void fail(const char* why);

    QWebSocket m_socket;
    QByteArray m_buffer;
    std::optional<QPromise<void>> m_opening;
    std::optional<QPromise<Answer>> m_waiting;
    QTimer m_deadline, m_beat;
    QElapsedTimer m_sent;
    int m_count = 0;
    double m_rtt = -1;
    bool m_lost = false;
};

} // namespace kumori
