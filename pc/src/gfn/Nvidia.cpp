#include "gfn/Nvidia.h"

#include <QTimeZone>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <exception>

namespace kumori {

using namespace Qt::StringLiterals;

// ---- Tokens ----

QString Tokens::service() const
{
    if (!id.isEmpty()) {
        const auto exp = nvidia::jwtExpiry(id);
        if (!exp.isValid() || exp > QDateTime::currentDateTimeUtc().addSecs(30)) return id;
    }
    return access;
}

QDateTime Tokens::staleAt() const
{
    const auto exp = id.isEmpty() ? QDateTime() : nvidia::jwtExpiry(id);
    return exp.isValid() && exp < expiresAt ? exp : expiresAt;
}

QByteArray Tokens::save() const
{
    return QJsonDocument(QJsonObject{{u"access"_s, access}, {u"refresh"_s, refresh}, {u"id"_s, id}, {u"client"_s, client}, {u"user"_s, user},
                                     {u"expiresAt"_s, expiresAt.toSecsSinceEpoch()}}).toJson(QJsonDocument::Compact);
}

Tokens Tokens::load(const QByteArray& bytes)
{
    const J j = J::parse(bytes);
    Tokens t{j["access"].string(), j["refresh"].string(), j["id"].string(), j["client"].string(), {}, j["user"].string()};
    t.expiresAt = QDateTime::fromSecsSinceEpoch(j["expiresAt"].integer().value_or(0), QTimeZone::UTC);
    return t;
}

static J jwtPayload(const QString& token)
{
    const auto parts = token.split(u'.');
    if (parts.size() < 2) return {};
    return J::parse(QByteArray::fromBase64(parts[1].toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

Profile Profile::from(const QString& jwt)
{
    const J j = jwtPayload(jwt);
    Profile p;
    p.userId = j["sub"].string();
    p.email = j["email"].string();
    p.name = j["preferred_username"].string();
    if (p.name.isEmpty()) {
        p.nameFromEmail = !p.email.isEmpty();
        p.name = p.nameFromEmail ? p.email.section(u'@', 0, 0) : u"Player"_s;
    }
    return p;
}

namespace nvidia {

static const QString authClientId = u"q61ddeJrVt7O90Nl-P-N7I36yctih4Ml6FyXLrb6j-U"_s;
static const QString browserClientId = u"ZU7sPN-miLujMD95LfOQ453IB0AtjM8sMyvgJ9wCXEQ"_s;
static const QString lcarsClientId = u"ec7e38d4-03af-4b58-b131-cfb0495903ab"_s;
static const QString clientVersion = u"2.0.87.131"_s;
static const QString browserUA = u"Mozilla/5.0 (X11; Linux x86_64; Steam Deck) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36"_s;
static const QString gfnUA = u"Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36 NVIDIACEFClient/HEAD/7b92719716 GFN-PC/2.0.87.131"_s;
static const QString bifrostUA = u"GFN-PC/30.0 (Linux) BifrostClientSDK/4.9 (38495286)"_s;
static const QString appUA = u"GFN-PC/22.0 (Android 14) PGC/3.8 (6.36.38319306) okhttp/4.12.0"_s;
static const QString anyJson = u"application/json, text/plain, */*"_s;
static const QString formType = u"application/x-www-form-urlencoded"_s;
static const QString playOrigin = u"https://play.geforcenow.com"_s;

QString defaultStreaming() { return u"https://prod.cloudmatchbeta.nvidiagrid.net/"_s; }

QDateTime jwtExpiry(const QString& token)
{
    const auto exp = jwtPayload(token)["exp"].integer().value_or(0);
    return exp > 0 ? QDateTime::fromSecsSinceEpoch(exp, QTimeZone::UTC) : QDateTime();
}

QString tierName(const QString& raw)
{
    const QString t = raw.toUpper();
    if (t == u"PRIORITY" || t == u"PERFORMANCE") return u"Performance"_s;
    return t.isEmpty() ? QString() : t.left(1) + t.mid(1).toLower();
}

// ---- Signing in ----

QCoro::Task<Provider> defaultProvider()
{
    HttpRequest r{.url = u"https://pcs.geforcenow.com/v1/serviceUrls"_s};
    r.header("Accept", u"application/json"_s).header("User-Agent", gfnUA);
    const J info = (co_await http::read(r))["gfnServiceInfo"];
    const QString wanted = info["defaultProvider"].string();
    Provider fallback;
    for (const auto& e : info["gfnServiceEndpoints"].array()) {
        Provider p{e["idpId"].string(), e["streamingServiceUrl"].string()};
        if (p.idpId.isEmpty()) continue;
        if (p.streamingUrl.isEmpty()) p.streamingUrl = defaultStreaming();
        if (!p.streamingUrl.endsWith(u'/')) p.streamingUrl += u'/';
        if (!wanted.isEmpty() && (e["loginProvider"].string() == wanted || e["loginProviderCode"].string() == wanted)) co_return p;
        if (fallback.idpId.isEmpty()) fallback = p;
    }
    co_return fallback.idpId.isEmpty() ? Provider{u"PDiAhv2kJTFeQ7WOPqiQ2tRZ7lGhR2X11dXvM4TZSxg"_s, defaultStreaming()} : fallback;
}

QCoro::Task<DeviceChallenge> startSignIn(Provider provider, QString deviceId)
{
    HttpRequest r{.url = u"https://login.nvidia.com/device/authorize"_s, .method = "POST"};
    r.header("Content-Type", formType).header("Accept", anyJson).header("Origin", playOrigin).header("Referer", playOrigin + u'/')
        .header("User-Agent", browserUA).header("x-device-id", deviceId).header("nv-client-id", authClientId)
        .header("nv-client-streamer", u"WEBRTC"_s).header("nv-client-type", u"BROWSER"_s).header("nv-client-platform-name", u"browser"_s)
        .header("nv-browser-type", u"CHROME"_s).header("nv-device-os", u"STEAMOS"_s).header("nv-device-type", u"CONSOLE"_s)
        .header("nv-device-model", u"STEAMDECK"_s).header("nv-device-make", u"VALVE"_s);
    r.body = http::form({{u"client_id"_s, authClientId}, {u"scope"_s, u"openid consent email tk_client age"_s}, {u"device_id"_s, deviceId},
                         {u"display_name"_s, u"Kumori"_s}, {u"idp_id"_s, provider.idpId}});
    const J j = co_await http::json(r);
    DeviceChallenge c{j["device_code"].string(), j["user_code"].string(), j["verification_uri"].string(), j["verification_uri_complete"].string()};
    if (c.deviceCode.isEmpty() || c.userCode.isEmpty() || c.uri.isEmpty()) throw ApiError(u"NVIDIA\u2019s sign-in service sent no code. Try again."_s);
    if (c.uriComplete.isEmpty()) c.uriComplete = c.uri;
    c.interval = int(std::clamp<qint64>(j["interval"].integer().value_or(5), 1, 60));
    c.expiresAt = QDateTime::currentDateTimeUtc().addSecs(std::clamp<qint64>(j["expires_in"].integer().value_or(600), 60, 3600));
    co_return c;
}

static std::optional<Tokens> tokensFrom(const J& j, const Tokens* old)
{
    Tokens t;
    t.access = j["access_token"].string();
    if (t.access.isEmpty()) return std::nullopt;
    t.refresh = j["refresh_token"].string();
    t.id = j["id_token"].string();
    t.client = j["client_token"].string();
    if (old) {
        if (t.refresh.isEmpty()) t.refresh = old->refresh;
        if (t.client.isEmpty()) t.client = old->client;
        t.user = old->user;
        // An expired ID token is not kept: its expiry would make every later call renew again.
        if (t.id.isEmpty() && !old->id.isEmpty()) {
            const auto exp = jwtExpiry(old->id);
            if (!exp.isValid() || exp > QDateTime::currentDateTimeUtc().addSecs(60)) t.id = old->id;
        }
    }
    t.expiresAt = QDateTime::currentDateTimeUtc().addSecs(j["expires_in"].integer().value_or(86400));
    return t;
}

QCoro::Task<Poll> pollSignIn(DeviceChallenge challenge)
{
    HttpRequest r{.url = u"https://login.nvidia.com/token"_s, .method = "POST"};
    r.header("Content-Type", formType).header("Accept", anyJson).header("Origin", playOrigin).header("Referer", playOrigin + u'/').header("User-Agent", browserUA);
    r.body = http::form({{u"grant_type"_s, u"urn:ietf:params:oauth:grant-type:device_code"_s}, {u"device_code"_s, challenge.deviceCode}, {u"client_id"_s, authClientId}});
    const auto a = co_await http::send(r);
    if (a.code < 200 || a.code >= 300) {
        const QString e = a.json["error"].string();
        if (e == u"authorization_pending") co_return Poll{Poll::Pending, {}};
        if (e == u"slow_down") co_return Poll{Poll::SlowDown, {}};
        if (e == u"expired_token") co_return Poll{Poll::Expired, {}};
        if (e == u"access_denied") co_return Poll{Poll::Denied, {}};
        throw ApiError(u"Sign-in failed (%1)."_s.arg(a.code), a.code);
    }
    const auto t = tokensFrom(a.json, nullptr);
    if (!t) throw ApiError(u"NVIDIA\u2019s sign-in service sent no token. Try again."_s);
    co_return Poll{Poll::Done, *t};
}

QCoro::Task<Tokens> withClientToken(Tokens tokens)
{
    HttpRequest r{.url = u"https://login.nvidia.com/client_token"_s};
    r.header("Authorization", u"Bearer "_s + tokens.access).header("Origin", u"https://nvfile"_s).header("Accept", anyJson).header("User-Agent", appUA);
    const J j = co_await http::json(r);
    const QString c = j["client_token"].string();
    if (c.isEmpty()) throw ApiError(u"NVIDIA\u2019s sign-in service sent no client token. Try again."_s);
    tokens.client = c;
    co_return tokens;
}

QCoro::Task<Tokens> renew(Tokens tokens, QString userId)
{
    using Fields = QList<QPair<QString, QString>>;
    QList<Fields> attempts;
    for (const auto& id : {authClientId, browserClientId}) {
        if (!tokens.client.isEmpty() && !userId.isEmpty())
            attempts << Fields{{u"grant_type"_s, u"urn:ietf:params:oauth:grant-type:client_token"_s}, {u"client_token"_s, tokens.client}, {u"client_id"_s, id}, {u"sub"_s, userId}};
    }
    for (const auto& id : {authClientId, browserClientId}) {
        if (!tokens.refresh.isEmpty()) attempts << Fields{{u"grant_type"_s, u"refresh_token"_s}, {u"refresh_token"_s, tokens.refresh}, {u"client_id"_s, id}};
    }
    // A busy or failing server says nothing about the sign-in. If another attempt is then
    // refused (often just the wrong client id), the busy answer is the one reported, so an outage
    // never signs anyone out.
    std::optional<ApiError> busy, last;
    for (const auto& fields : attempts) {
        try {
            HttpRequest r{.url = u"https://login.nvidia.com/token"_s, .method = "POST"};
            r.header("Content-Type", formType).header("Origin", u"https://nvfile"_s).header("Accept", anyJson).header("User-Agent", appUA);
            r.body = http::form(fields);
            if (const auto t = tokensFrom(co_await http::json(r), &tokens)) co_return *t;
        } catch (const NetworkError&) {
            throw; // no other way of asking will do better
        } catch (const ApiError& e) {
            last = e;
            if (!busy && (e.code() == 429 || e.code() >= 500)) busy = e;
        }
    }
    if (busy) throw *busy;
    if (last) throw *last;
    throw ApiError(u"Your sign-in has expired."_s, 401);
}

// ---- The account ----

void accountHeaders(HttpRequest& r)
{
    r.header("nv-client-id", lcarsClientId).header("nv-client-type", u"NATIVE"_s).header("nv-client-version", clientVersion)
        .header("nv-client-streamer", u"NVIDIA-CLASSIC"_s).header("nv-device-os", u"WINDOWS"_s).header("nv-device-type", u"DESKTOP"_s);
}

static void lcars(HttpRequest& r, const QString& token)
{
    accountHeaders(r);
    r.header("Accept", anyJson).header("Authorization", u"GFNJWT "_s + token).header("nv-device-os", u"LINUX"_s)
        .header("nv-device-make", u"GENERIC"_s).header("nv-device-model", u"PC"_s).header("x-nv-client-identity", u"GFN-PC"_s).header("User-Agent", gfnUA);
}

QCoro::Task<ServerInfo> serverInfo(QString streamingBase, QString token)
{
    HttpRequest r{.url = streamingBase + u"v2/serverInfo"_s};
    lcars(r, token);
    const J j = co_await http::read(r);
    ServerInfo out;
    out.vpcId = j["requestStatus"]["serverId"].string();
    if (out.vpcId.isEmpty()) throw ApiError(u"GeForce NOW didn\u2019t say which region you\u2019re in. Try again."_s);
    QSet<QString> seen;
    for (const auto& e : j["metaData"].array()) {
        const QString key = e["key"].string();
        QString value = e["value"].string();
        if (key.isEmpty() || key.startsWith(u"gfn-"_s) || !value.startsWith(u"https://"_s)) continue;
        if (!value.endsWith(u'/')) value += u'/';
        if (seen.contains(value)) continue;
        seen.insert(value);
        out.regions << Region{key, value};
    }
    std::ranges::sort(out.regions, {}, &Region::name);
    co_return out;
}

QCoro::Task<Membership> membership(QString token, QString userId, QString vpcId)
{
    QUrlQuery q;
    q.addQueryItem(u"serviceName"_s, u"gfn_pc"_s);
    q.addQueryItem(u"languageCode"_s, u"en_US"_s);
    q.addQueryItem(u"vpcId"_s, vpcId.isEmpty() ? u"NP-AMS-08"_s : vpcId);
    q.addQueryItem(u"userId"_s, http::escape(userId));
    HttpRequest r{.url = u"https://mes.geforcenow.com/v4/subscriptions?"_s + q.toString(QUrl::FullyEncoded)};
    accountHeaders(r);
    r.header("Authorization", u"GFNJWT "_s + token).header("Accept", u"application/json"_s);
    const J j = co_await http::read(r);
    Membership m;
    QList<AllowedMode> all, entitled;
    for (const auto& e : j["features"]["resolutions"].array()) {
        const AllowedMode a{int(e["widthInPixels"].integer().value_or(0)), int(e["heightInPixels"].integer().value_or(0)), int(e["framesPerSecond"].integer().value_or(0))};
        if (a.width <= 0 || a.height <= 0 || a.fps <= 0) continue;
        if (!all.contains(a)) all << a;
        if (e["isEntitled"].boolean().value_or(true) && !entitled.contains(a)) entitled << a;
    }
    // Some accounts list every mode without flags. Then all of them are allowed.
    m.modes = entitled.isEmpty() ? all : entitled;
    std::ranges::sort(m.modes, [](const AllowedMode& a, const AllowedMode& b) { return std::tie(a.height, a.fps, a.width) > std::tie(b.height, b.fps, b.width); });
    for (const auto& f : j["features"]["features"].array()) {
        if (f["key"].string() != u"SUPPORTED_DLSS_FG_MULTIPLIERS") continue;
        for (const auto& v : f["setValue"].array()) m.frameMultipliers << v.string().toUpper();
    }
    m.tier = tierName(j["membershipTier"].string());
    if (const auto minutes = j["remainingTimeInMinutes"].number()) m.hoursLeft = *minutes / 60;
    // The whole month's, or what it is made of. Without either only the hours left are shown.
    double whole = j["totalTimeInMinutes"].number().value_or(0);
    if (whole <= 0) for (const char* part : {"allottedTimeInMinutes", "purchasedTimeInMinutes", "rolledOverTimeInMinutes"}) whole += j[part].number().value_or(0);
    if (whole > 0) m.hoursTotal = whole / 60;
    for (const auto& e : j["features"]["features"].array()) if (e["key"].string() == u"HDR_ENABLED") m.hdr = e["textValue"].string() == u"true";
    m.unlimited = j["subType"].string() == u"UNLIMITED";
    co_return m;
}

// ---- The catalogue ----

static const QString appFields = uR"(
  id title developerName publisherName genres shortDescription
  library { favorited }
  images { KEY_ART KEY_IMAGE GAME_BOX_ART TV_BANNER HERO_IMAGE MARQUEE_HERO_IMAGE FEATURE_IMAGE GAME_LOGO SCREENSHOTS }
  variants {
    id appStore storeUrl
    gfn { status library { status selected lastPlayedDate } }
  }
)"_s;

static QCoro::Task<J> askOnce(QString token, QString text, QJsonObject variables)
{
    HttpRequest r{.url = u"https://games.geforce.com/graphql"_s, .method = "POST"};
    lcars(r, token);
    r.header("Content-Type", u"application/json"_s).header("Origin", playOrigin).header("Referer", playOrigin + u'/').header("nv-browser-type", u"CHROME"_s);
    r.body = QJsonDocument(QJsonObject{{u"query"_s, text}, {u"variables"_s, variables}}).toJson(QJsonDocument::Compact);
    const J j = co_await http::read(r);
    // A failed lookup answers 200 with `errors` and no data. That is a failure, not an empty library.
    if (!j["data"].isObject()) {
        const QString m = j["errors"].at(0)["message"].string();
        if (!m.isEmpty()) throw ApiError(u"GeForce NOW couldn\u2019t load your games. Try again."_s, 400);
        throw ApiError(u"GeForce NOW sent an empty answer. Try again."_s);
    }
    co_return j["data"];
}

static QCoro::Task<J> ask(QString token, QString text, QJsonObject variables)
{
    try {
        co_return co_await askOnce(token, text, variables);
    } catch (const ApiError& e) {
        if (e.code() != 400) throw;
    }
    // Not every version of the catalogue has descriptions. Ask again without them.
    co_return co_await askOnce(token, text.replace(u" shortDescription"_s, QString()), variables);
}

static QCoro::Task<QList<Game>> apps(QString token, QString vpcId, QJsonObject filters, QString sort, int pages, int count, QString text = {})
{
    const bool searching = !text.isEmpty();
    const QString q = uR"(query Apps($vpcId: String!, $locale: String!, $sortString: String!, $fetchCount: Int!, $cursor: String!, %1$filters: AppFilterFields!) {
  apps(vpcId: $vpcId, language: $locale, orderBy: $sortString, first: $fetchCount, after: $cursor, %2filters: $filters) {
    numberReturned pageInfo { hasNextPage endCursor totalCount }
    items { %3 }
  }
})"_s.arg(searching ? u"$searchString: String!, "_s : QString(), searching ? u"searchQuery: $searchString, "_s : QString(), appFields);
    QList<Game> games;
    QSet<QString> seen;
    QString cursor;
    for (int page = 0; page < pages; ++page) {
        QJsonObject vars{{u"vpcId"_s, vpcId}, {u"locale"_s, u"en_US"_s}, {u"sortString"_s, sort}, {u"fetchCount"_s, count}, {u"cursor"_s, cursor}, {u"filters"_s, filters}};
        if (searching) vars[u"searchString"_s] = text;
        const J a = (co_await ask(token, q, vars))["apps"];
        if (!a.isObject()) throw ApiError(u"GeForce NOW sent an empty answer. Try again."_s);
        for (const auto& item : a["items"].array()) {
            // A list that changes between two pages can hand the same game over twice.
            if (auto g = Game::from(item); g && !seen.contains(g->id)) {
                seen.insert(g->id);
                games << *g;
            }
        }
        const QString next = a["pageInfo"]["endCursor"].string();
        if (!a["pageInfo"]["hasNextPage"].isTrue() || next.isEmpty() || next == cursor) break;
        cursor = next;
    }
    co_return games;
}

QCoro::Task<QList<Game>> library(QString token, QString vpcId)
{
    const QJsonObject owned{{u"variants"_s, QJsonObject{{u"gfn"_s, QJsonObject{{u"library"_s, QJsonObject{{u"status"_s, QJsonObject{{u"notEquals"_s, u"NOT_OWNED"_s}}}}}}}}}};
    return apps(token, vpcId, owned, u"variants.gfn.library.lastPlayedDate:DESC,computedValues.libraryAddedDate:DESC,sortName:ASC"_s, 60, 100);
}

QCoro::Task<QList<Game>> search(QString token, QString vpcId, QString text)
{
    return apps(token, vpcId, {}, u"itemMetadata.relevance:DESC,sortName:ASC"_s, 1, 60, text);
}

QCoro::Task<QList<Shelf>> shelves(QString token, QString vpcId)
{
    const QString q = uR"(query GetPanels($vpcId: String!, $locale: String!, $panelNames: [String]!) {
  panels(vpcId: $vpcId, language: $locale, names: $panelNames) {
    name
    sections { id title items { __typename ... on GameItem { app { %1 } } } }
  }
})"_s.arg(appFields);
    const J data = co_await ask(token, q, {{u"vpcId"_s, vpcId}, {u"locale"_s, u"en_US"_s}, {u"panelNames"_s, QJsonArray{u"MAIN"_s}}});
    if (!data["panels"].isArray()) throw ApiError(u"GeForce NOW sent an empty answer. Try again."_s);
    QList<Shelf> out;
    for (const auto& panel : data["panels"].array()) {
        int i = 0;
        for (const auto& s : panel["sections"].array()) {
            Shelf shelf{s["id"].string(), s["title"].string(), {}};
            if (shelf.id.isEmpty()) shelf.id = QString::number(i);
            ++i;
            QSet<QString> seen;
            for (const auto& item : s["items"].array()) {
                if (auto g = Game::from(item["app"]); g && !seen.contains(g->id)) {
                    seen.insert(g->id);
                    shelf.games << *g;
                }
            }
            if (!shelf.games.isEmpty()) out << shelf;
        }
    }
    co_return out;
}

QCoro::Task<QList<ActiveSession>> activeSessions(QString streamingBase, QString token, QString deviceId)
{
    HttpRequest r{.url = streamingBase + u"v2/session"_s};
    accountHeaders(r);
    r.header("User-Agent", bifrostUA).header("Authorization", u"GFNJWT "_s + token).header("Content-Type", u"text/plain"_s).header("nv-device-os", u"LINUX"_s)
        .header("nv-device-make", u"UNKNOWN"_s).header("nv-device-model", u"UNKNOWN"_s).header("x-device-id", deviceId).header("x-nv-client-identity", bifrostUA);
    QList<ActiveSession> out;
    const J j = co_await http::read(r);
    for (const auto& s : j["sessions"].array()) {
        if (const auto a = ActiveSession::from(s, streamingBase)) out << *a;
    }
    co_return out;
}

} // namespace nvidia
} // namespace kumori
