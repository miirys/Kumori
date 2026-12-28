#include "gfn/Cloudmatch.h"

#include "input/KeyboardLayout.h"

#include <QCoroTimer>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <chrono>

namespace kumori {

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(cloudLog, "kumori.sessions")

// The service's status for a claim on a session that is still being played.
static constexpr int NotPaused = 34;

static const QString unreadable = u"GeForce NOW sent an answer Kumori couldn\u2019t read. Try again."_s;
static const QString hasEnded = u"That session has ended."_s;

Cloudmatch::Cloudmatch(TokenSource token, QString clientId, QString deviceId)
    : m_token(std::move(token)), m_clientId(std::move(clientId)), m_deviceId(std::move(deviceId)) {}

bool Cloudmatch::isZoneHost(const QString& host)
{
    return host.contains(u"cloudmatchbeta.nvidiagrid.net"_s) || host.contains(u"cloudmatch.nvidiagrid.net"_s);
}

QString Cloudmatch::hostOf(const QString& url)
{
    static const QRegularExpression scheme(u"^[a-z]+://"_s);
    return QString(url).remove(scheme).section(u'/', 0, 0);
}

static QString hostName(const QString& url)
{
    static const QRegularExpression shape(u"^(?:rtsps?|wss|https)://([^/:]+)"_s, QRegularExpression::CaseInsensitiveOption);
    const auto m = shape.match(url);
    return m.hasMatch() ? m.captured(1) : QString();
}

static QString trimSlash(QString s)
{
    while (s.endsWith(u'/')) s.chop(1);
    return s;
}

HttpRequest Cloudmatch::request(const QString& url, const char* method, const QString& token, Route as, bool origin) const
{
    const Identity id = Identity::of(as);
    HttpRequest r{.url = url, .method = method};
    r.header("User-Agent", id.userAgent).header("Authorization", u"GFNJWT "_s + token).header("Content-Type", u"application/json"_s)
        .header("nv-browser-type", u"CHROME"_s).header("nv-client-id", m_clientId).header("nv-client-streamer", id.streamer)
        .header("nv-client-type", id.clientType).header("nv-client-version", Identity::clientVersion()).header("nv-device-make", id.deviceMake)
        .header("nv-device-model", id.deviceModel).header("nv-device-os", id.deviceOs).header("nv-device-type", id.deviceType).header("x-device-id", m_deviceId);
    if (origin) r.header("Origin", u"https://play.geforcenow.com"_s).header("Referer", u"https://play.geforcenow.com/"_s);
    return r;
}

QCoro::Task<J> Cloudmatch::sendOnce(HttpRequest r)
{
    const auto a = co_await http::send(std::move(r));
    const J status = a.json["requestStatus"];
    const int code = int(status["statusCode"].integer().value_or(0));
    if (a.code < 200 || a.code >= 300 || (status.exists() && code != 1)) {
        const J unified = status["unifiedErrorCode"];
        const QString ref = unified.isNumber() ? QString::number(unified.integer().value_or(0), 16).toUpper() : unified.string();
        QString text = sessionMessage(code, a.code, ref);
        // The code is what tells one refusal from another.
        if (code > 1 && !text.contains(u"Error"_s)) text += u" (Error %1)"_s.arg(code);
        throw SessionError(text, code, a.code, status["statusDescription"].string());
    }
    if (!a.json.exists()) throw SessionError(unreadable, 0, a.code);
    co_return a.json;
}

QCoro::Task<J> Cloudmatch::send(HttpRequest r)
{
    std::optional<SessionError> refused;
    try {
        co_return co_await sendOnce(r);
    } catch (const SessionError& e) {
        if (e.code() != 401 || m_cancelled) throw;
        refused = e;
    }
    // The token was refused before its time: revoked, or the clock is off. Renew and ask once more.
    QString fresh;
    try {
        fresh = co_await m_token(true);
    } catch (const std::exception&) {
        throw *refused;
    }
    r.header("Authorization", u"GFNJWT "_s + fresh);
    co_return co_await sendOnce(std::move(r));
}

QCoro::Task<void> Cloudmatch::pause(int ms)
{
    co_await QCoro::sleepFor(std::chrono::milliseconds(ms));
    if (m_cancelled) throw Cancelled();
}

QCoro::Task<CloudSession> Cloudmatch::create(QString streamingBase, LaunchRequest r)
{
    const auto self = shared_from_this();
    bool number = false;
    r.appId.toLongLong(&number);
    if (!number) throw SessionError(u"Kumori can\u2019t start this game yet."_s);
    m_route = r.route;
    const QString base = trimSlash(streamingBase);
    auto req = request(base + u"/v2/session?keyboardLayout="_s + keyboardLayout() + u"&languageCode=en_US"_s, "POST", co_await m_token(false), m_route, true);
    req.body = QJsonDocument(QJsonObject{{u"sessionRequestData"_s, sessionBody(r, m_deviceId, false)}}).toJson(QJsonDocument::Compact);
    auto made = parse(co_await send(std::move(req)), base);
    made.transport = transportOf(m_route);
    co_return made;
}

QCoro::Task<CloudSession> Cloudmatch::get(QString base, QString id)
{
    auto s = parse(co_await send(request(base + u"/v2/session/"_s + id, "GET", co_await m_token(false), m_route, false)), base);
    s.transport = transportOf(m_route);
    co_return s;
}

QCoro::Task<CloudSession> Cloudmatch::poll(CloudSession session)
{
    const auto self = shared_from_this();
    auto next = co_await get(session.controlBase, session.id);
    if (next.ready() && isZoneHost(hostOf(session.controlBase)) && !next.serverHost.isEmpty() && !isZoneHost(next.serverHost)) {
        const QString rig = u"https://"_s + next.serverHost;
        try {
            co_return co_await get(rig, session.id);
        } catch (const ApiError&) {
        }
        next.controlBase = rig;
    }
    co_return next;
}

QCoro::Task<void> Cloudmatch::report(CloudSession session, QList<AdUpdate> updates)
{
    const auto self = shared_from_this();
    auto req = request(session.controlBase + u"/v2/session/"_s + session.id, "PUT", co_await m_token(false), m_route, true);
    req.body = QJsonDocument(adBody(updates)).toJson(QJsonDocument::Compact);
    co_await send(std::move(req));
}

LaunchRequest Cloudmatch::adopting(LaunchRequest r, const CloudSession& s, bool allowNative)
{
    if (s.mode.width <= 0 || s.mode.height <= 0) return r;
    const int fps = s.mode.fps > 0 ? s.mode.fps : r.mode.fps;
    r.mode = {s.mode.width, s.mode.height, fps};
    const bool native = !s.nativeEndpoints.isEmpty() || r.mode.height > 1440 || fps > 120;
    r.route = allowNative && native ? Route::Native : Route::Web;
    // More than the browser client is ever given would set the stream up for a picture that never comes.
    if (r.route == Route::Web && (r.mode.height > 1440 || r.mode.fps > 120)) r.mode = {1920, 1080, 60};
    return r;
}

// Every address that may answer for a session. The rig it ran on is first, but a rig forgets a
// session once its player has left, and only the region still knows it then.
static QStringList basesOf(const ActiveSession& a)
{
    QStringList out;
    for (const QString& host : QStringList{a.serverHost} + a.hosts + QStringList{Cloudmatch::hostOf(a.streamingBase)}) {
        const QString base = u"https://"_s + host;
        // One that starts with a dot is a stand-in for a rig that was not chosen yet.
        if (!host.isEmpty() && !host.startsWith(u'.') && !out.contains(base)) out << base;
    }
    return out;
}

QCoro::Task<CloudSession> Cloudmatch::claim(ActiveSession active, LaunchRequest r, bool adopt, bool allowNative)
{
    const auto self = shared_from_this();
    m_route = r.route;
    QStringList bases = basesOf(active);
    // For the log: what kind of place gave which answer, and never its address.
    const auto tell = [](const char* what, const QString& base, int code) {
        qCInfo(cloudLog).noquote() << what << (isZoneHost(hostOf(base)) ? "at a region:" : "at the rig:") << code;
    };

    // One address saying that it has no such session doesn't make it so. The next one is asked.
    std::optional<CloudSession> current;
    for (int i = 0; i < bases.size() && !current; ++i) {
        const QString base = bases[i];
        try {
            current = co_await get(base, active.sessionId);
            tell("resume, asked", base, 200);
        } catch (const ApiError& e) {
            tell("resume, asked", base, e.code());
        }
        if (m_cancelled) throw Cancelled();
        if (!current) continue;
        bases.move(i, 0);
        // A region names the rig, and the rig is the one to talk to when it answers.
        const QString rig = u"https://"_s + current->serverHost;
        if (!isZoneHost(hostOf(base)) || current->serverHost.isEmpty() || current->serverHost.startsWith(u'.') || bases.contains(rig)) continue;
        try {
            current = co_await get(rig, active.sessionId);
            bases.prepend(rig);
        } catch (const ApiError& e) {
            tell("resume, asked", rig, e.code());
        }
    }
    if (m_cancelled) throw Cancelled();
    // One that is still queued or being set up can only be followed. Claim it once it is ready.
    int misses = 0;
    while (current && current->status == 1) {
        if (onQueue) onQueue(current->queuePosition);
        if (onWait) onWait(*current);
        co_await pause(current->queuePosition > 10 ? 4000 : 1500);
        try {
            current = co_await get(bases.first(), active.sessionId);
            misses = 0;
            if (current->status < 1 || current->status > 6) throw SessionError(u"The session ended before it was ready."_s, -1);
        } catch (const SessionError& e) {
            if (e.ended()) throw SessionError(hasEnded, 0, 404);
            if (e.statusCode() != 0 || ++misses > 20) throw;
        } catch (const ApiError&) {
            if (++misses > 20) throw;
        }
    }
    if (adopt && current) r = adopting(r, *current, allowNative);
    m_route = r.route;
    m_claimed = r;
    r.appId = active.appId;
    const QByteArray ask = QJsonDocument(QJsonObject{{u"action"_s, 2}, {u"data"_s, u"RESUME"_s}, {u"sessionRequestData"_s, sessionBody(r, m_deviceId, true)}, {u"metaData"_s, QJsonArray()}})
                               .toJson(QJsonDocument::Compact);
    QString base;
    std::optional<SessionError> refused;
    for (const QString& to : std::as_const(bases)) {
        auto req = request(to + u"/v2/session/"_s + active.sessionId + u"?keyboardLayout="_s + keyboardLayout() + u"&languageCode=en_US"_s, "PUT", co_await m_token(false), m_route, true);
        req.body = ask;
        try {
            co_await send(std::move(req));
            base = to;
        } catch (const SessionError& e) {
            tell("resume, claimed", to, e.statusCode() ? e.statusCode() : e.code());
            // Nobody has left the session, as after a crash. It can be picked up as it is.
            if (e.statusCode() == NotPaused || e.detail().contains(u"NOT_PAUSED"_s)) base = to;
            // What is wrong with the account is wrong everywhere. Anything else one place says
            // nothing about the others.
            else if (e.refusal() == Refusal::Account) throw;
            else if (e.code() != 404) refused = e;
        } catch (const ApiError& e) {
            // Nobody there. A rig that has been given back no longer answers at all.
            tell("resume, claimed", to, e.code());
            if (to == bases.last() && !refused) throw;
        }
        if (m_cancelled) throw Cancelled();
        if (!base.isEmpty()) break;
    }
    if (base.isEmpty()) throw refused ? *refused : SessionError(hasEnded, 0, 404);
    tell("resume, taken", base, 200);
    misses = 0;
    int unlisted = 0;
    for (int attempt = 0; attempt < 90; ++attempt) {
        if (attempt > 0) co_await pause(1000);
        try {
            auto s = co_await get(base, active.sessionId);
            misses = 0;
            // A native one can be ready a little before it says where to connect.
            if (s.ready() && (r.route != Route::Native || !s.nativeEndpoints.isEmpty() || ++unlisted > 20)) co_return s;
            // 4 to 6 is a session its player has left. It stays that until the claim has gone through.
            if (s.status < 1 || s.status > 6) throw SessionError(hasEnded, SessionError::Over);
        } catch (const SessionError& e) {
            if (e.statusCode() == SessionError::Over) throw SessionError(hasEnded, 0, 404);
            if (e.statusCode() != 0 && e.code() != 404) throw;
            // The claim was taken, so a place that doesn't know the session yet is given a moment.
            if (e.code() == 404) {
                if (++misses >= 6) throw SessionError(hasEnded, 0, 404);
                base = bases[(bases.indexOf(base) + 1) % bases.size()];
            }
        } catch (const ApiError&) {
        }
    }
    throw SessionError(u"The session didn\u2019t come back. It may have ended on the other device."_s);
}

QStringList Cloudmatch::endBases(const ActiveSession& a) { return basesOf(a); }

QCoro::Task<bool> Cloudmatch::end(QString id, QStringList bases)
{
    const auto self = shared_from_this();
    QString token;
    try {
        token = co_await m_token(false);
    } catch (const std::exception&) {
        co_return false;
    }
    QSet<QString> tried;
    bool unknown = false, unsure = false;
    // A session started as one kind of client may refuse an end asked as the other.
    const Route other = m_route == Route::Native ? Route::Web : Route::Native;
    for (const auto& raw : bases) {
        const QString base = trimSlash(raw);
        if (base.isEmpty() || tried.contains(base)) continue;
        tried.insert(base);
        for (Route who : {m_route, other}) {
            try {
                co_await send(request(base + u"/v2/session/"_s + id, "DELETE", token, who, false));
                co_return true;
            } catch (const SessionError& e) {
                // A rig says this about a session that its region still keeps, so the rest are asked too.
                (e.ended() ? unknown : unsure) = true;
                if (e.ended()) break;
            } catch (const std::exception&) {
                unsure = true;
            }
        }
    }
    co_return unknown && !unsure;
}

// ---- Reading a session ----

static QStringList headerTokens(const J& v)
{
    QStringList out;
    if (v.isObject()) {
        const auto o = v.raw().toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            const QString s = J(it.value()).string();
            if (!s.isEmpty()) out << it.key() + u'.' + s;
        }
        return out;
    }
    for (const auto& e : v.array()) {
        if (e.isString()) {
            if (!e.string().isEmpty()) out << e.string();
        } else if (!e["key"].string().isEmpty() && !e["value"].string().isEmpty()) {
            out << e["key"].string() + u'.' + e["value"].string();
        }
    }
    return out;
}

static QString signalingAddress(const QString& path, const QString& host)
{
    if (path.startsWith(u"rtsp"_s)) return u"wss://%1/nvst/"_s.arg(hostName(path).isEmpty() ? host + u":443"_s : hostName(path));
    if (path.startsWith(u"wss://"_s)) return path;
    if (path.startsWith(u"https://"_s)) return u"wss://"_s + path.mid(8);
    if (path.startsWith(u'/')) return u"wss://%1:443%2"_s.arg(host, path);
    return u"wss://%1:443/nvst/"_s.arg(host);
}

CloudSession Cloudmatch::parse(const J& j, const QString& base)
{
    const J s = j["session"];
    if (!s.isObject()) throw SessionError(unreadable);
    const auto conns = s["connectionInfo"].array();
    const auto usage = [](const J& c) { return c["usage"].integer().value_or(-1); };
    const auto path = [](const J& c) { return c["resourcePath"].string(); };
    const auto pick = [&](auto&& fits) -> J {
        for (const auto& c : conns) if (fits(c)) return c;
        return {};
    };
    // Signaling: the usage 14 entry with an address, then any usage 14 entry, then a wss one of 16.
    J signal = pick([&](const J& c) { return usage(c) == 14 && !c["ip"].firstString().isEmpty(); });
    if (!signal.exists()) signal = pick([&](const J& c) { return usage(c) == 14; });
    if (!signal.exists()) signal = pick([&](const J& c) { return usage(c) == 16 && (path(c).startsWith(u"wss://"_s) || path(c).startsWith(u"https://"_s)); });

    CloudSession out;
    out.id = s["sessionId"].string();
    out.status = int(s["status"].integer().value_or(0));
    out.controlBase = base;
    for (const J& where : {s, s["seatSetupInfo"], s["sessionProgress"], s["progressInfo"]}) {
        if (out.queuePosition <= 0) out.queuePosition = int(where["queuePosition"].integer().value_or(0));
        for (const char* k : {"seatSetupEta", "eta"}) if (out.setupMs <= 0) out.setupMs = int(where[k].integer().value_or(0));
    }
    out.serverHost = signal["ip"].firstString();
    if (out.serverHost.isEmpty()) out.serverHost = hostName(path(signal));
    const QString control = s["sessionControlInfo"]["ip"].firstString();
    if (out.serverHost.isEmpty()) out.serverHost = control;
    if (!out.serverHost.isEmpty()) out.signalingUrl = signalingAddress(path(signal), out.serverHost);
    out.signalingQuery = signal["queryParameters"].string();
    out.signalingProtocols = headerTokens(signal["headers"]);

    // Where the native route's second socket goes, for a rig that names no place for the pictures.
    for (int u : {17, 2}) {
        for (const auto& c : conns) if (out.bundlePort <= 0 && usage(c) == u) out.bundlePort = int(c["port"].integer().value_or(0));
    }

    // The media address, for a rig that leaves it out of its candidates.
    const auto port = [&](const J& c) {
        const auto p = c["port"].integer().value_or(0);
        return int(p > 0 ? p : QUrl(path(c)).port(0));
    };
    for (int u : {2, 17, 14}) {
        for (const auto& c : conns) {
            if (usage(c) != u || port(c) <= 0) continue;
            QString host = c["ip"].firstString();
            if (host.isEmpty()) host = hostName(path(c));
            if (host.isEmpty() && u == 14) host = out.serverHost;
            if (host.isEmpty() || (u == 14 && port(c) <= out.mediaPort)) continue;
            out.mediaHost = host;
            out.mediaPort = port(c);
            if (u != 14) break;
        }
        if (out.mediaPort > 0) break;
    }
    for (const auto& o : s["iceServerConfiguration"]["iceServers"].array()) {
        IceServer server{{}, o["username"].string(), o["credential"].string()};
        if (o["urls"].isString()) server.urls << o["urls"].string();
        for (const auto& u : o["urls"].array()) if (!u.string().isEmpty()) server.urls << u.string();
        if (!server.urls.isEmpty()) out.ice << server;
    }
    out.gpu = s["gpuType"].string();
    out.finerHud = s["finalizedStreamingFeatures"]["hudStreamingMode"].integer().value_or(0) == 1;
    out.tenBit = s["finalizedStreamingFeatures"]["bitDepth"].integer().value_or(0) == 1;
    out.dlss = s["finalizedStreamingFeatures"]["dlssOverrides"].raw().toObject();
    out.modeFromServer = s["monitorSettings"].at(0).isObject();
    out.hdr = s["monitorSettings"].at(0)["sdrHdrMode"].integer().value_or(0) == 1;
    const J monitor = out.modeFromServer ? s["monitorSettings"].at(0) : s["sessionRequestData"]["clientRequestMonitorSettings"].at(0);
    out.mode = {int(monitor["widthInPixels"].integer().value_or(0)), int(monitor["heightInPixels"].integer().value_or(0)), int(monitor["framesPerSecond"].integer().value_or(0))};
    out.ads = QueueAds::from(s);
    // Never rewritten and never guessed: the native receiver connects to exactly what is listed.
    out.nativeEndpoints = nativeEndpoints(s["connectionInfo"], out.serverHost.isEmpty() ? control : out.serverHost);
    return out;
}

} // namespace kumori
