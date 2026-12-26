#include "stream/webrtc/Signaling.h"

#include "gfn/Launch.h"

#include <QJsonDocument>
#include <QUrlQuery>
#include <QUuid>
#include <QWebSocketHandshakeOptions>

namespace kumori {

using namespace Qt::StringLiterals;

Signaling::Signaling(QString sessionId, QString resolution, QObject* parent)
    : QObject(parent), m_name(u"peer-"_s + QUuid::createUuid().toString(QUuid::Id128).left(12)), m_sessionId(std::move(sessionId)), m_resolution(std::move(resolution))
{
    m_beat.setInterval(5000);
    connect(&m_beat, &QTimer::timeout, this, [this] { send({{u"hb"_s, 1}}); });
    connect(&m_socket, &QWebSocket::connected, this, [this] {
        // The rig sends its offer once it knows who is asking.
        introduce();
        m_beat.start();
        emit opened();
    });
    connect(&m_socket, &QWebSocket::textMessageReceived, this, [this](const QString& t) { handle(t.toUtf8()); });
    connect(&m_socket, &QWebSocket::binaryMessageReceived, this, &Signaling::handle);
    connect(&m_socket, &QWebSocket::disconnected, this, [this] { finish(u"socket closed"_s); });
    connect(&m_socket, &QWebSocket::errorOccurred, this, [this] { finish(u"socket failed"_s); });
}

Signaling::~Signaling()
{
    m_done = true;
    m_socket.abort();
}

void Signaling::open(const QString& address, const QString& query, const QStringList& protocols)
{
    QString path = address.section(u'#', 0, 0).section(u'?', 0, 0);
    if (const auto at = path.indexOf(u"://"); at >= 0) path = path.mid(at + 3);
    while (path.endsWith(u'/')) path.chop(1);
    if (!path.endsWith(u"/sign_in")) path += u"/sign_in"_s;
    QUrl url(u"wss://"_s + path);
    if (url.host().isEmpty()) {
        QMetaObject::invokeMethod(this, [this] { finish(u"bad address"_s); }, Qt::QueuedConnection);
        return;
    }
    QUrlQuery q{{u"peer_id"_s, m_name}, {u"version"_s, u"2"_s}, {u"peer_role"_s, u"1"_s}, {u"pairing_id"_s, m_sessionId}};
    for (const auto& [k, v] : QUrlQuery(query.startsWith(u'?') ? query.mid(1) : query).queryItems()) if (!q.hasQueryItem(k)) q.addQueryItem(k, v);
    url.setQuery(q);
    QNetworkRequest r(url);
    r.setRawHeader("Origin", "https://play.geforcenow.com");
    r.setRawHeader("User-Agent", Identity::of(Route::Web).userAgent.toUtf8());
    QWebSocketHandshakeOptions options;
    options.setSubprotocols(QStringList{u"x-nv-sessionid."_s + m_sessionId} + protocols);
    m_socket.open(r, options);
}

void Signaling::introduce()
{
    send({{u"ackid"_s, ++m_ack},
          {u"peer_info"_s, QJsonObject{{u"browser"_s, u"Chrome"_s}, {u"browserVersion"_s, u"131"_s}, {u"connected"_s, true}, {u"id"_s, m_self}, {u"name"_s, m_name},
                                       {u"peerRole"_s, 0}, {u"resolution"_s, m_resolution}, {u"version"_s, 2}}}});
}

static std::optional<int> number(const QJsonValue& v)
{
    if (v.isDouble()) return v.toInt();
    bool ok = false;
    const int n = v.toString().toInt(&ok);
    return ok ? std::optional(n) : std::nullopt;
}

void Signaling::handle(const QByteArray& text)
{
    const auto o = QJsonDocument::fromJson(text).object();
    if (o.isEmpty() || m_done) return;
    const auto info = o[u"peer_info"_s].toObject();
    bool mine = false;
    if (info[u"name"_s].toString() == m_name) {
        // The server's answer to the introduction carries the number it gave this peer.
        if (const auto id = number(info[u"id"_s])) {
            mine = *id == m_self;
            if (*id != m_self) {
                m_self = *id;
                introduce();
            }
        }
    }
    if (const auto ack = number(o[u"ackid"_s]); ack && !mine) send({{u"ack"_s, *ack}});
    if (!o[u"error"_s].toString().isEmpty()) {
        finish(o[u"error"_s].toString() == u"peerRemoved" ? u"peer removed"_s : u"server error"_s);
        return;
    }
    if (o.contains(u"hb"_s)) {
        send({{u"hb"_s, 1}});
        return;
    }
    const auto letter = o[u"peer_msg"_s].toObject();
    if (letter.isEmpty()) return;
    if (const auto from = number(letter[u"from"_s])) m_rig = *from;
    const QString body = letter[u"msg"_s].toString();
    if (body.trimmed() == u"BYE") {
        finish(u"goodbye"_s);
        return;
    }
    const auto m = QJsonDocument::fromJson(body.toUtf8()).object();
    if (m[u"type"_s].toString() == u"offer" && !m[u"sdp"_s].toString().isEmpty()) emit offered(m[u"sdp"_s].toString(), m[u"nvstServerOverrides"_s].toString());
    else if (const QString c = m[u"candidate"_s].toString(); !c.isEmpty()) {
        const QString mid = m[u"sdpMid"_s].toString();
        emit candidate(c, mid.isEmpty() ? QString::number(number(m[u"sdpMLineIndex"_s]).value_or(0)) : mid);
    }
}

void Signaling::toRig(const QJsonObject& message)
{
    const QString text = QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact));
    send({{u"peer_msg"_s, QJsonObject{{u"from"_s, m_self}, {u"to"_s, m_rig}, {u"msg"_s, text}}}, {u"ackid"_s, ++m_ack}});
}

void Signaling::sendAnswer(const QString& sdp, const QString& companion) { toRig({{u"type"_s, u"answer"_s}, {u"sdp"_s, sdp}, {u"nvstSdp"_s, companion}}); }

void Signaling::sendCandidate(const QString& c, const QString& mid) { toRig({{u"candidate"_s, c}, {u"sdpMid"_s, mid}, {u"sdpMLineIndex"_s, mid.toInt()}}); }

void Signaling::askForKeyframe() { toRig({{u"type"_s, u"request_keyframe"_s}, {u"reason"_s, u"decode"_s}, {u"backlogFrames"_s, 0}, {u"attempt"_s, 1}}); }

void Signaling::send(const QJsonObject& o)
{
    if (!m_done && m_socket.state() == QAbstractSocket::ConnectedState) m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

void Signaling::finish(const QString& why)
{
    if (m_done) return;
    m_done = true;
    m_beat.stop();
    emit closed(why);
}

} // namespace kumori
