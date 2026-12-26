#pragma once

#include <QHostAddress>
#include <QJsonObject>
#include <QTimer>
#include <QWebSocket>

namespace kumori {

// The socket that sets up a stream: the rig sends its offer and where it can be reached, Kumori
// sends its answer. Messages between the two ride inside `peer_msg`, and every one that carries an
// `ackid` is acknowledged.
class Signaling : public QObject {
    Q_OBJECT

public:
    Signaling(QString sessionId, QString resolution, QObject* parent);
    ~Signaling() override;

    void open(const QString& url, const QString& query, const QStringList& protocols);
    void sendAnswer(const QString& sdp, const QString& companion);
    void sendCandidate(const QString& candidate, const QString& mid);
    void askForKeyframe();
    // Where the server is, while the socket is open.
    QHostAddress server() const { return m_socket.peerAddress(); }
    quint16 port() const { return m_socket.peerPort(); }

signals:
    void opened();
    // `insisted` holds settings the rig wants whatever the answer says.
    void offered(const QString& sdp, const QString& insisted);
    void candidate(const QString& candidate, const QString& mid);
    // `why` is one of a few fixed words, never the server's own text.
    void closed(const QString& why);

private:
    void handle(const QByteArray& text);
    void introduce();
    void toRig(const QJsonObject& message);
    void send(const QJsonObject& o);
    void finish(const QString& why);

    QWebSocket m_socket;
    QTimer m_beat;
    // New for every sign-in: the server will not take back a peer it dropped.
    QString m_name, m_sessionId, m_resolution;
    int m_self = 0, m_rig = 1, m_ack = 0;
    bool m_done = false;
};

} // namespace kumori
