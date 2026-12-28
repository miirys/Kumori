#include "gfn/Stores.h"

#include "gfn/Nvidia.h"

#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace kumori::stores {

using namespace Qt::StringLiterals;

static const QString linking = u"https://als.geforcenow.com/v1"_s;

QList<Link> links(const J& data)
{
    QList<Link> out;
    for (const auto& d : data["appStoreDefinitions"].array()) {
        Link l;
        l.code = d["store"].string().toUpper();
        if (l.code.isEmpty() || l.code == u"NONE" || l.code == u"UNKNOWN") continue;
        l.name = label(l.code);
        l.order = int(d["sortOrder"].integer().value_or(1000));
        l.links = d["accountLinkingMetadata"]["isSupported"].isTrue();
        for (const auto& f : d["features"].array()) {
            const QString kind = f["__typename"].string();
            if (kind == u"AccountLinkingSso") l.links = l.links || f["supported"].isTrue();
            if (kind == u"AccountGamesSyncing") l.syncs = f["supported"].isTrue();
        }
        out << l;
    }
    for (const auto& s : data["userAccount"]["storesData"].array()) {
        const QString code = s["store"].string().toUpper();
        if (code.isEmpty()) continue;
        auto l = std::ranges::find(out, code, &Link::code);
        if (l == out.end()) l = out.insert(out.end(), Link{.code = code, .name = label(code), .order = 1000});
        const J link = s["accountLinkingData"], sync = link["accountSyncingData"];
        // Seconds, counted from now. 0 and -1 stand for one that doesn't run out.
        const auto left = link["expiresIn"].integer().value_or(0);
        l->state = left < -1 ? Link::State::Expired : Link::State::Connected;
        l->account = link["userDisplayName"].string();
        if (const auto n = sync["totalNumberOfSyncedGfnGames"].integer()) l->games = int(*n);
        l->synced = isoDate(sync["syncDate"].string());
        const QString how = sync["syncState"].string();
        l->sync = how == u"SYNC_SUCCESS" ? Link::Sync::Done : how == u"SYNC_DENIED" ? Link::Sync::Private : how == u"PROFILE_NOT_CREATED" ? Link::Sync::NoProfile
            : how == u"SYNC_FAILED" ? Link::Sync::Failed : Link::Sync::Unknown;
    }
    out.removeIf([](const Link& l) { return l.state == Link::State::Apart && !l.links && !l.syncs; });
    std::ranges::stable_sort(out, {}, [](const Link& l) { return l.order; });
    return out;
}

QCoro::Task<QList<Link>> read(QString token)
{
    const QString account = uR"(query Stores { userAccount { storesData { store accountLinkingData {
  userDisplayName expiresIn accountSyncingData { totalNumberOfSyncedGfnGames syncState syncDate }
} } } })"_s;
    const QString known = uR"(query StoreDefinitions($locale: String!) { appStoreDefinitions(language: $locale) {
  store sortOrder accountLinkingMetadata { isSupported }
  features { __typename ... on AccountLinkingSso { supported } ... on AccountGamesSyncing { supported } }
} })"_s;
    auto asked = nvidia::ask(token, known, {{u"locale"_s, u"en_US"_s}});
    const J mine = co_await nvidia::ask(token, account, {});
    QJsonObject both{{u"userAccount"_s, mine["userAccount"].raw()}};
    both[u"appStoreDefinitions"_s] = (co_await asked)["appStoreDefinitions"].raw();
    co_return links(J(both));
}

static HttpRequest request(const QString& path, const char* method, const QString& token)
{
    HttpRequest r{.url = linking + path, .method = method};
    nvidia::accountHeaders(r);
    r.header("Authorization", u"Bearer "_s + token).header("Accept", u"application/json"_s).header("Content-Type", u"application/json"_s)
        .header("Origin", u"https://play.geforcenow.com"_s).header("Referer", u"https://play.geforcenow.com/"_s);
    return r;
}

QCoro::Task<QUrl> signInPage(QString token, QString store, QString back)
{
    const J j = co_await http::json(request(u"/login_url?platform=%1&redirect_uri=%2&client_id=gfn-pc"_s.arg(http::escape(store), http::escape(back)), "GET", token));
    const QUrl url(j["login_url"].string(), QUrl::StrictMode);
    if (url.scheme() != u"https" || url.host().isEmpty()) throw ApiError(u"NVIDIA sent no sign-in page for this store. Try again."_s);
    co_return url;
}

static QCoro::Task<void> change(HttpRequest r, bool goneIsFine)
{
    const auto a = co_await http::send(std::move(r));
    if ((a.code < 200 || a.code >= 300) && !(goneIsFine && a.code == 404)) throw ApiError(u"NVIDIA\u2019s servers returned error %1. Try again in a moment."_s.arg(a.code), a.code);
}

QCoro::Task<void> sync(QString token, QString store)
{
    auto r = request(u"/sync/"_s + http::escape(store), "POST", token);
    r.body = "{}";
    return change(std::move(r), false);
}

QCoro::Task<void> disconnect(QString token, QString store) { return change(request(u"/linking/"_s + http::escape(store), "DELETE", token), true); }

Return returned(const QByteArray& head, const QString& store)
{
    const auto parts = head.left(head.indexOf('\r')).split(' ');
    if (parts.size() != 3 || parts[0] != "GET" || !parts[1].startsWith('/') || !parts[2].startsWith("HTTP/1.")) return {};
    const QUrl url = QUrl::fromEncoded("http://localhost" + parts[1], QUrl::StrictMode);
    const QUrlQuery q(url);
    if (!url.isValid() || q.queryItemValue(u"platform"_s).compare(store, Qt::CaseInsensitive) != 0) return {};
    return {true, q.hasQueryItem(u"error"_s)};
}

QUrl closingPage(const QString& store, bool failed)
{
    QUrl url(u"https://static-als.nvidia.com/result"_s);
    QUrlQuery q{{u"platform"_s, store}, {u"ui_locales"_s, u"en_US"_s}};
    if (failed) q.addQueryItem(u"error"_s, u"accountlink_fail"_s);
    url.setQuery(q);
    return url;
}

} // namespace kumori::stores
