#include "gfn/Playtime.h"

#include "gfn/Models.h"
#include "gfn/Nvidia.h"

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace kumori {

using namespace Qt::StringLiterals;

static Q_LOGGING_CATEGORY(playtimeLog, "kumori.playtime")

namespace playtime {

QString key(const QString& title)
{
    QString out;
    for (const QChar c : title.toLower()) if (c.isLetterOrNumber()) out += c;
    return out;
}

QString label(double seconds)
{
    if (!std::isfinite(seconds)) return u"Unlimited"_s;
    const auto s = qint64(std::llround(seconds));
    if (s <= 0) return u"None"_s;
    if (s < 60) return u"Under a minute"_s;
    const auto m = s / 60;
    if (m < 60) return u"%1 min"_s.arg(m);
    if (m >= 600 || m % 60 == 0) return u"%1 h"_s.arg(m / 60);
    return u"%1 h %2 min"_s.arg(m / 60).arg(m % 60);
}

QList<PlayedSession> parse(const J& j)
{
    QList<PlayedSession> out;
    for (const auto& e : j["sessionHistory"].array()) {
        PlayedSession s;
        s.title = e["gameTitle"].string();
        s.start = e["sessionStartDate"].string();
        s.startDate = isoDate(s.start);
        s.seconds = int(std::clamp(e["totalPlaytime"].number().value_or(0), 0.0, 1e6) * 60); // it counts in minutes
        if (!s.title.isEmpty() && s.startDate.isValid()) out << s;
    }
    return out;
}

// What the account's playtime page on nvidia.com is made of. It is asked the way that page asks: with
// the ID token in a header of its own, and for whole months of playtime.
QCoro::Task<QList<PlayedSession>> fetch(QString token, QString access)
{
    int style = 0;
    const auto ask = [&](QString what, QUrlQuery q, int how) -> QCoro::Task<HttpAnswer> {
        q.addQueryItem(u"locale"_s, u"en-us"_s);
        HttpRequest r{.url = u"https://api-prod.nvidia.com/gfn-paywall-api/api/v2/"_s + what + u'?' + q.toString(QUrl::FullyEncoded)};
        r.header("Accept", u"application/json"_s).header("Content-Type", u"application/json"_s).header("idToken", how == 1 ? access : token);
        if (how == 2) r.header("Authorization", u"GFNJWT "_s + token);
        return http::send(r);
    };
    const auto good = [](const HttpAnswer& a) { return a.code >= 200 && a.code < 300; };

    HttpAnswer plan;
    for (style = 0; style < 3; ++style) {
        plan = co_await ask(u"subscriptions"_s, {}, style);
        qCInfo(playtimeLog) << "plan, way" << style << "|" << plan.code;
        if (good(plan)) break;
        if (plan.code != 400 && plan.code != 401 && plan.code != 403) co_return QList<PlayedSession>();
    }
    if (!good(plan)) co_return QList<PlayedSession>();

    const QString kind = plan.json["productSubType"].string();
    const auto month = plan.json["timecapDetails"];
    const auto either = [&](std::initializer_list<const char*> names) {
        for (const char* n : names) if (const auto d = isoDate(plan.json[n].string()); d.isValid()) return d;
        return QDateTime();
    };
    QDateTime from = isoDate(month["spanStartDate"].string()), to = isoDate(month["spanEndDate"].string());
    if (!from.isValid() || !to.isValid()) {
        from = either({"subscriptionStartDate"});
        to = either({"nextBillingDate", "nextEventDate", "expirationDate"});
    }
    if (!from.isValid() || !to.isValid() || from >= to) co_return QList<PlayedSession>();

    QHash<QString, PlayedSession> all;
    for (int back = 0, empty = 0; back < 12 && empty < 2; ++back) {
        QUrlQuery q;
        q.addQueryItem(u"subType"_s, kind);
        q.addQueryItem(u"spanStartDate"_s, from.toUTC().toString(Qt::ISODateWithMs));
        q.addQueryItem(u"spanEndDate"_s, to.toUTC().toString(Qt::ISODateWithMs));
        q.addQueryItem(u"paginate"_s, u"false"_s);
        const auto answer = co_await ask(u"userplaytime/sessionshistory"_s, q, style);
        const auto found = good(answer) ? parse(answer.json) : QList<PlayedSession>();
        qCInfo(playtimeLog) << "month" << -back << "|" << answer.code << "|" << found.size() << "sessions";
        if (!good(answer)) break;
        for (const auto& s : found) all.insert(s.id(), s);
        empty = found.isEmpty() ? empty + 1 : 0;
        to = from;
        from = from.addMonths(-1);
    }
    co_return all.values();
}

} // namespace playtime

// ---- What is kept ----

static QString historyPath() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/playtime.json"_s; }

PlayHistory PlayHistory::of(QList<PlayedSession> list)
{
    PlayHistory h;
    std::ranges::sort(list, [](const auto& a, const auto& b) { return a.startDate > b.startDate; });
    QHash<QString, GameTotal> by;
    for (const auto& s : list) {
        const QString k = playtime::key(s.title);
        auto& t = by[k];
        if (t.title.isEmpty()) t = {k, s.title, 0, 0};
        t.seconds += s.seconds;
        ++t.count;
        h.seconds[k] += s.seconds;
        if (s.startDate.isValid() && (!h.last.value(k).isValid() || s.startDate > h.last[k])) h.last[k] = s.startDate;
    }
    h.games = by.values();
    std::ranges::sort(h.games, [](const auto& a, const auto& b) { return a.seconds != b.seconds ? a.seconds > b.seconds : a.title < b.title; });
    h.sessions = std::move(list);
    return h;
}

static QList<PlayedSession> readKept()
{
    QList<PlayedSession> out;
    QFile f(historyPath());
    if (!f.open(QIODevice::ReadOnly)) return out;
    for (const auto& e : J::parse(f.readAll()).array()) {
        PlayedSession s{e["title"].string(), e["start"].string(), int(e["seconds"].integer().value_or(0)), isoDate(e["date"].string()),
                        e["store"].string(), e["resolution"].string(), e["device"].string(), int(e["fps"].integer().value_or(0))};
        if (!s.title.isEmpty()) out << s;
    }
    return out;
}

PlayHistory PlayHistory::remembered() { return of(readKept()); }

PlayHistory PlayHistory::remember(const QList<PlayedSession>& more)
{
    // Every session seen is kept, so the totals keep growing past what the service gives back.
    QHash<QString, PlayedSession> all;
    for (const auto& s : readKept()) all.insert(s.id(), s);
    for (const auto& s : more) all.insert(s.id(), s);
    auto h = of(all.values());
    QJsonArray a;
    for (const auto& s : h.sessions) {
        a.append(QJsonObject{{u"title"_s, s.title}, {u"start"_s, s.start}, {u"seconds"_s, s.seconds}, {u"date"_s, s.startDate.toUTC().toString(Qt::ISODateWithMs)},
                             {u"store"_s, s.store}, {u"resolution"_s, s.resolution}, {u"device"_s, s.device}, {u"fps"_s, s.fps}});
    }
    QDir().mkpath(QFileInfo(historyPath()).path());
    QSaveFile f(historyPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        f.commit();
    }
    return h;
}

void PlayHistory::forget() { QFile::remove(historyPath()); }

} // namespace kumori
