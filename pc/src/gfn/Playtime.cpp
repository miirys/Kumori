#include "gfn/Playtime.h"

#include "gfn/Models.h"
#include "gfn/Nvidia.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace kumori {

using namespace Qt::StringLiterals;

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

// The answer's shape is not documented and has changed, so any object in it with a game's name
// and a length, or a start and an end, counts as a session.
static QDateTime dateFrom(const J& v)
{
    if (v.isNumber()) {
        const double t = v.number().value_or(0);
        return QDateTime::fromMSecsSinceEpoch(qint64(t > 1e11 ? t : t * 1000), QTimeZone::UTC);
    }
    return isoDate(v.string());
}

static std::optional<int> whole(double v) { return std::isfinite(v) && v >= 0 && v < 1e9 ? std::optional(int(v)) : std::nullopt; }

static std::optional<int> isoLength(const QString& s)
{
    double total = 0;
    QString number;
    for (const QChar c : s.mid(2)) {
        if (c.isDigit() || c == u'.') {
            number += c;
            continue;
        }
        const double n = number.toDouble();
        number.clear();
        total += c == u'H' ? n * 3600 : c == u'M' ? n * 60 : c == u'S' ? n : 0;
    }
    return whole(total);
}

static std::optional<int> lengthFrom(const J& v, const QString& name)
{
    if (v.isObject()) {
        const double t = v["hours"].number().value_or(0) * 3600 + v["minutes"].number().value_or(0) * 60 + v["seconds"].number().value_or(0);
        return t > 0 ? whole(t) : std::nullopt;
    }
    if (v.string().startsWith(u"PT"_s)) return isoLength(v.string());
    const auto n = v.number();
    if (!n) return std::nullopt;
    if (name.endsWith(u"ms"_s) || name.contains(u"milli"_s)) return whole(*n / 1000);
    if (name.contains(u"hour"_s)) return whole(*n * 3600);
    if (name.contains(u"sec"_s)) return whole(*n);
    if (name.contains(u"min"_s) || name.contains(u"playtime"_s)) return whole(*n * 60);
    return whole(*n > 200000 ? *n / 1000 : *n);
}

static std::optional<PlayedSession> sessionFrom(const QJsonObject& o)
{
    const auto find = [&](std::initializer_list<const char*> words, auto&& fits) -> QString {
        for (const char* w : words) {
            for (auto it = o.begin(); it != o.end(); ++it) {
                if (it.key().contains(QLatin1String(w), Qt::CaseInsensitive) && fits(it.key().toLower(), J(it.value()))) return it.key();
            }
        }
        return {};
    };
    const auto text = [](const QString&, const J& v) { return v.isString() && !v.string().isEmpty(); };
    const auto number = [](const QString&, const J& v) { return v.isNumber(); };
    const QString title = find({"gamename", "gametitle", "title", "appname", "game"}, text);
    if (title.isEmpty()) return std::nullopt;
    const QString start = find({"start"}, [](const QString&, const J&) { return true; });
    const QString end = find({"end"}, [](const QString& k, const J&) {
        for (const char* other : {"spend", "vendor", "calendar", "gender", "render"}) if (k.contains(QLatin1String(other))) return false;
        return true;
    });
    PlayedSession s;
    s.title = o[title].toString();
    s.start = J(o[start]).string();
    s.startDate = dateFrom(J(o[start]));
    const QDateTime until = end.isEmpty() ? QDateTime() : dateFrom(J(o[end]));
    std::optional<int> length;
    if (s.startDate.isValid() && until.isValid() && until > s.startDate) length = whole(double(s.startDate.secsTo(until)));
    if (!length) {
        const QString k = find({"duration", "hour", "minute", "second", "playtime", "timeplayed", "length"},
                               [](const QString& k, const J&) { return !k.contains(u"start"_s) && !k.contains(u"end"_s); });
        if (!k.isEmpty()) length = lengthFrom(J(o[k]), k.toLower());
    }
    if (!length) return std::nullopt;
    s.seconds = *length;
    s.store = o[find({"store", "platform", "launcher"}, text)].toString();
    s.device = o[find({"device", "client"}, text)].toString();
    s.resolution = o[find({"resolution"}, text)].toString();
    if (s.resolution.isEmpty()) {
        const int h = o[find({"height"}, number)].toInt();
        if (h > 0) s.resolution = h >= 2160 ? u"4K"_s : u"%1p"_s.arg(h);
    }
    s.fps = o[find({"fps", "framerate", "frame_rate"}, number)].toInt();
    return s;
}

static void walk(const QJsonValue& v, QList<PlayedSession>& out)
{
    if (v.isArray()) {
        for (const auto& e : v.toArray()) walk(e, out);
    } else if (v.isObject()) {
        const auto o = v.toObject();
        if (auto s = sessionFrom(o)) out << *s;
        else for (const auto& e : o) walk(e, out);
    }
}

QList<PlayedSession> parse(const J& j)
{
    QList<PlayedSession> out;
    walk(j.raw(), out);
    return out;
}

QCoro::Task<QList<PlayedSession>> fetch(QString token, QString access, bool unlimited)
{
    // How the service wants to be asked is not settled: which header carries the sign-in and which
    // parameters go with it. It is worked out on the first span and kept for the rest.
    struct Style { int auth, extra; };
    std::optional<Style> style;
    QHash<QString, PlayedSession> all;
    const auto ask = [&](QDateTime a, QDateTime b, Style st) -> QCoro::Task<HttpAnswer> {
        QUrlQuery q;
        q.addQueryItem(u"spanStartDate"_s, a.toUTC().toString(Qt::ISODateWithMs));
        q.addQueryItem(u"spanEndDate"_s, b.toUTC().toString(Qt::ISODateWithMs));
        if (st.extra > 0) q.addQueryItem(u"subType"_s, unlimited ? u"UNLIMITED"_s : u"TIME_CAPPED"_s);
        if (st.extra > 1) {
            q.addQueryItem(u"locale"_s, u"en-US"_s);
            q.addQueryItem(u"paginate"_s, u"false"_s);
        }
        HttpRequest r{.url = u"https://api-prod.nvidia.com/gfn-paywall-api/api/v2/userplaytime/sessionshistory?"_s + q.toString(QUrl::FullyEncoded)};
        nvidia::accountHeaders(r);
        r.header("Accept", u"application/json"_s);
        if (st.auth <= 1 || st.auth == 3) r.header("idtoken", token);
        if (st.auth == 1 || st.auth == 2) r.header("Authorization", u"GFNJWT "_s + token);
        if (st.auth >= 3) r.header("Authorization", u"Bearer "_s + access);
        return http::send(r);
    };
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QDateTime from(QDate(now.date().year(), now.date().month(), 1), QTime(0, 0), QTimeZone::UTC), to = now;
    int empty = 0;
    for (int month = 0; month < 12 && empty < 2; ++month) {
        QList<std::pair<QDateTime, QDateTime>> spans{{from, to}};
        int found = 0;
        for (int asked = 0; !spans.isEmpty() && asked < 40; ++asked) {
            const auto [a, b] = spans.takeFirst();
            HttpAnswer answer;
            if (style) {
                answer = co_await ask(a, b, *style);
            } else {
                // A header that is refused is refused whatever comes with it, so only the ones
                // that got further are asked again.
                QList<int> auths{0, 1, 2, 3, 4};
                for (int extra = 0; extra < 3 && !style; ++extra) {
                    for (const int auth : QList<int>(auths)) {
                        answer = co_await ask(a, b, {auth, extra});
                        if (answer.code == 401 || answer.code == 403) auths.removeOne(auth);
                        if (answer.code < 200 || answer.code >= 300 || !answer.json.exists()) continue;
                        style = Style{auth, extra};
                        break;
                    }
                }
            }
            if (answer.code >= 200 && answer.code < 300) {
                for (const auto& s : parse(answer.json)) {
                    all.insert(s.id(), s);
                    ++found;
                }
            } else if (answer.code == 400 && a.secsTo(b) > 130000 && (style || asked < 3)) {
                // Most likely the span crosses a billing period. Ask for each half.
                const auto mid = a.addSecs(a.secsTo(b) / 2);
                spans.prepend({mid, b});
                spans.prepend({a, mid});
            } else if (!style) {
                co_return QList<PlayedSession>();
            }
        }
        empty = found ? 0 : empty + 1;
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
