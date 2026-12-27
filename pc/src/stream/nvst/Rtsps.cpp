#include "stream/nvst/Rtsps.h"

#include <QHostAddress>
#include <QLoggingCategory>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QSslConfiguration>

namespace kumori {

using namespace Qt::StringLiterals;

static Q_LOGGING_CATEGORY(rtspsLog, "kumori.rtsps")

// What a line looks like without what it says: every letter becomes an a and every digit a 9.
static QByteArray shape(QByteArray line)
{
    line.truncate(60);
    for (char& c : line) c = c >= '0' && c <= '9' ? '9' : (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ? 'a' : c > ' ' && c < 127 ? c : ' ';
    return line;
}

static std::exception_ptr error(const char* why) { return std::make_exception_ptr(RtspsError(why)); }

Rtsps::Rtsps(QObject* parent) : QObject(parent)
{
    m_socket.setProxy(QNetworkProxy::NoProxy);
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, [this] { fail("no answer in time"); });
    connect(&m_socket, &QWebSocket::connected, this, [this] {
        m_deadline.stop();
        if (!m_opening) return;
        auto p = std::move(*m_opening);
        m_opening.reset();
        p.finish();
    });
    connect(&m_socket, &QWebSocket::errorOccurred, this, [this] {
        if (m_beat.isActive()) {
            m_lost = true;
            qCInfo(rtspsLog) << "the control connection broke, error" << int(m_socket.error());
        }
        fail("the connection was refused or lost");
    });
    connect(&m_socket, &QWebSocket::disconnected, this, [this] {
        if (m_beat.isActive()) {
            m_lost = true;
            qCInfo(rtspsLog) << "the rig closed the control connection, code" << int(m_socket.closeCode());
        }
        fail("the rig closed the control connection");
    });
    connect(&m_socket, &QWebSocket::textMessageReceived, this, [this](const QString& t) { read(t.toUtf8()); });
    connect(&m_socket, &QWebSocket::binaryMessageReceived, this, &Rtsps::read);
}

Rtsps::~Rtsps()
{
    m_socket.disconnect(this);
    fail("closed");
}

QFuture<void> Rtsps::open(const QUrl& endpoint, const QString& session)
{
    m_opening.emplace();
    m_opening->start();
    auto future = m_opening->future();
    QUrl url = endpoint;
    url.setScheme(u"wss"_s);
    if (url.port() < 0) url.setPort(322);
    url.setPath(u"/rtsp"_s);
    QNetworkRequest r(url);
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setProtocol(QSsl::TlsV1_2OrLater);
    r.setSslConfiguration(tls);
    r.setRawHeader("Content-Length", "0");
    r.setRawHeader("x-nv-sessionid", session.toUtf8());
    m_deadline.start(10000);
    m_socket.open(r);
    return future;
}

void Rtsps::write(const QByteArray& method, const QByteArray& address, const Headers& headers, const QByteArray& body)
{
    const QByteArray n = QByteArray::number(++m_count);
    QByteArray m = method + ' ' + address + " RTSP/1.0\r\nCSeq: " + n + "\r\nRequest-Id: " + n + "\r\n";
    for (const auto& [name, value] : headers) m += name + ": " + value + "\r\n";
    if (!body.isEmpty()) m += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    m_socket.sendTextMessage(QString::fromUtf8(m + "\r\n" + body));
}

QFuture<Rtsps::Answer> Rtsps::ask(const QByteArray& method, const QByteArray& address, const Headers& headers, const QByteArray& body, int ms)
{
    if (m_waiting) fail("another request came first");
    m_waiting.emplace();
    m_waiting->start();
    auto future = m_waiting->future();
    if (m_socket.state() != QAbstractSocket::ConnectedState) {
        fail("the control connection is closed");
        return future;
    }
    m_sent.start();
    m_deadline.start(ms);
    write(method, address, headers, body);
    return future;
}

void Rtsps::read(const QByteArray& chunk)
{
    m_buffer += chunk;
    while (true) {
        while (m_buffer.startsWith('\r') || m_buffer.startsWith('\n')) m_buffer.remove(0, 1);
        auto head = m_buffer.indexOf("\r\n\r\n");
        qsizetype gap = 4;
        if (const auto bare = m_buffer.indexOf("\n\n"); bare >= 0 && (head < 0 || bare < head)) {
            head = bare;
            gap = 2;
        }
        if (head < 0) {
            if (m_buffer.size() > (4 << 20)) fail("an answer without an end");
            return;
        }
        const auto lines = m_buffer.first(head).split('\n');
        const auto status = lines[0].simplified().split(' ');
        const QByteArray version = status[0].toUpper();
        Answer a;
        if (status.size() > 1 && (version.startsWith("RTSP/") || version.startsWith("HTTP/"))) a.code = status[1].toInt();
        for (const QByteArray& line : lines.sliced(1)) {
            const auto colon = line.indexOf(':');
            if (colon > 0) a.headers[line.first(colon).trimmed().toLower()] = line.sliced(colon + 1).trimmed();
        }
        const auto length = a.headers.value("content-length").toLongLong();
        if (length < 0 || length > (4 << 20)) {
            fail("an answer that is too long");
            return;
        }
        if (m_buffer.size() < head + gap + length) return;
        a.body = m_buffer.sliced(head + gap, length);
        m_buffer.remove(0, head + gap + length);
        // Something the rig says by itself. The answer is still to come.
        if (a.code == 0) {
            qCInfo(rtspsLog).noquote() << "passed over" << shape(lines[0].trimmed()) << "with" << lines.size() - 1 << "headers and" << length << "bytes";
            continue;
        }
        // The answer to a question that was given up on.
        if (!m_waiting || (a.headers.contains("cseq") && a.headers["cseq"].toInt() < m_count)) continue;
        m_deadline.stop();
        if (const double ms = double(m_sent.nsecsElapsed()) / 1e6; m_beat.isActive() || m_rtt < 0 || ms < m_rtt) m_rtt = ms;
        auto p = std::move(*m_waiting);
        m_waiting.reset();
        p.addResult(std::move(a));
        p.finish();
    }
}

void Rtsps::fail(const char* why)
{
    m_deadline.stop();
    m_beat.stop();
    if (auto p = std::exchange(m_opening, std::nullopt)) {
        p->setException(error(why));
        p->finish();
    }
    if (auto p = std::exchange(m_waiting, std::nullopt)) {
        p->setException(error(why));
        p->finish();
    }
}

void Rtsps::keepAlive(const QByteArray& address, const Headers& headers)
{
    m_beat.setInterval(2000);
    m_beat.disconnect();
    // The rig says it does not know this request, and that is answer enough.
    connect(&m_beat, &QTimer::timeout, this, [=, this] {
        if (!m_waiting) ask("GET_PARAMETER", address, headers, {}, 10000);
    });
    m_beat.start();
}

void Rtsps::stop()
{
    m_beat.stop();
    fail("closed");
    m_socket.disconnect(this);
    m_socket.abort();
}

void Rtsps::sayAndLeave(const QByteArray& method, const QByteArray& address, const Headers& headers)
{
    if (m_socket.state() == QAbstractSocket::ConnectedState) {
        write(method, address, headers, {});
        m_socket.flush();
    }
    stop();
}

} // namespace kumori
