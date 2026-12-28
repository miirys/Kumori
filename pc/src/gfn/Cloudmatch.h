#pragma once

#include "core/Http.h"
#include "gfn/Ads.h"
#include "gfn/Launch.h"
#include "gfn/Models.h"

#include <functional>

namespace kumori {

struct IceServer {
    QStringList urls;
    QString username, credential;
};

// One session as the session service describes it.
struct CloudSession {
    QString id;
    int status = 0; // 1 setting up or queued, 2 ready, 3 streaming
    int queuePosition = 0;
    int setupMs = 0; // how long the service thinks the rig still needs, or 0
    QString controlBase; // where to poll and end it
    QString serverHost;
    QString signalingUrl, signalingQuery;
    QStringList signalingProtocols;
    QString mediaHost;
    int mediaPort = 0;
    int bundlePort = 0; // the native route's, when the service names one
    QList<IceServer> ice;
    QString gpu;
    Mode mode;                 // zero when the service gave none
    bool modeFromServer = false; // false when it only echoes what was asked for
    QueueAds ads;
    bool finerHud = false; // the service lets the rig spend more on the game's own signs and text
    bool tenBit = false;   // the service agreed to ten bits
    QJsonObject dlss;      // what it agreed to change about the game's DLSS
    bool hdr = false;      // and to HDR
    QStringList nativeEndpoints;
    Transport transport = Transport::WebRtc;

    bool valid() const { return !id.isEmpty(); }
    bool ready() const { return status == 2 || status == 3; }
};

class SessionError : public ApiError {
public:
    SessionError(QString message, int status = 0, int http = 0, QString detail = {})
        : ApiError(std::move(message), http), m_status(status), m_detail(std::move(detail)) {}
    int statusCode() const { return m_status; }
    const QString& detail() const { return m_detail; }
    Refusal refusal() const { return classify(m_status, code(), m_detail); }
    // Kumori's own status for a session whose listing says that it is over.
    static constexpr int Over = -1;
    // And for a queue whose ads can't be played here.
    static constexpr int BrowserAds = -2;
    // The session is no longer there: nothing left to connect to or to end.
    bool ended() const { return code() == 404 || m_status == Over; }

private:
    int m_status;
    QString m_detail;
};

// The attempt was called off. Nothing to tell the player.
class Cancelled : public std::exception {};

// The session service: start a game on a rig, follow it through the queue, pick up one that is
// already running, and end it. One of these belongs to one launch, so polls, claims and ends look
// like the client that asked.
class Cloudmatch : public std::enable_shared_from_this<Cloudmatch> {
public:
    using TokenSource = std::function<QCoro::Task<QString>(bool force)>;

    Cloudmatch(TokenSource token, QString clientId, QString deviceId);

    QCoro::Task<CloudSession> create(QString streamingBase, LaunchRequest request);
    // Once a seat is ready the rig itself is asked, not the load balancer.
    QCoro::Task<CloudSession> poll(CloudSession session);
    // Takes over a running session. With `adopt` it keeps the size and rate it already runs at: a
    // rig asked to come back at another mode can fail to.
    QCoro::Task<CloudSession> claim(ActiveSession active, LaunchRequest request, bool adopt, bool allowNative);
    // Asks each place, as each kind of client, until one takes it. True when the session is gone.
    QCoro::Task<bool> end(QString id, QStringList bases);

    void cancel() { m_cancelled = true; }
    bool cancelled() const { return m_cancelled; }

    std::function<void(int)> onQueue;
    // Each time a session that is taken over was still waiting.
    std::function<void(const CloudSession&)> onWait;
    // What became of the queue's ads.
    QCoro::Task<void> report(CloudSession session, QList<AdUpdate> updates);
    // What the last claim really asked for.
    const std::optional<LaunchRequest>& claimed() const { return m_claimed; }

    static QStringList endBases(const ActiveSession& a);
    static bool isZoneHost(const QString& host);
    static QString hostOf(const QString& url);
    static LaunchRequest adopting(LaunchRequest r, const CloudSession& s, bool allowNative);
    static CloudSession parse(const J& j, const QString& base);

private:
    HttpRequest request(const QString& url, const char* method, const QString& token, Route as, bool origin) const;
    QCoro::Task<J> send(HttpRequest r);
    static QCoro::Task<J> sendOnce(HttpRequest r);
    QCoro::Task<CloudSession> get(QString base, QString id);
    QCoro::Task<void> pause(int ms);

    TokenSource m_token;
    QString m_clientId, m_deviceId;
    Route m_route = Route::Web;
    std::optional<LaunchRequest> m_claimed;
    bool m_cancelled = false;
};

} // namespace kumori
