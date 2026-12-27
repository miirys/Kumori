#include "gfn/Playtime.h"

#include "gfn/Models.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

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
        const PlayedSession s{e["title"].string(), e["start"].string(), int(e["seconds"].integer().value_or(0)), isoDate(e["date"].string()), e["own"].boolean().value_or(false)};
        if (!s.title.isEmpty()) out << s;
    }
    return out;
}

PlayHistory PlayHistory::remembered() { return of(readKept()); }

static PlayHistory keep(const QHash<QString, PlayedSession>& all)
{
    auto h = PlayHistory::of(all.values());
    QJsonArray a;
    for (const auto& s : h.sessions) {
        QJsonObject o{{u"title"_s, s.title}, {u"start"_s, s.start}, {u"seconds"_s, s.seconds}, {u"date"_s, s.startDate.toUTC().toString(Qt::ISODateWithMs)}};
        if (s.own) o[u"own"_s] = true;
        a.append(o);
    }
    QDir().mkpath(QFileInfo(historyPath()).path());
    QSaveFile f(historyPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        f.commit();
    }
    return h;
}

PlayHistory PlayHistory::remember(const QList<PlayedSession>& more)
{
    QHash<QString, PlayedSession> all;
    for (const auto& s : readKept()) all.insert(s.id(), s);
    for (const auto& s : more) all.insert(s.id(), s);
    return keep(all);
}

PlayHistory PlayHistory::account(const QList<PlayedSession>& list)
{
    QHash<QString, PlayedSession> all;
    QDateTime newest;
    for (const auto& s : list) {
        all.insert(s.id(), s);
        const auto end = s.startDate.addSecs(s.seconds + 60);
        if (!newest.isValid() || end > newest) newest = end;
    }
    for (const auto& s : readKept()) if (!s.own || !newest.isValid() || s.startDate > newest) if (!all.contains(s.id())) all.insert(s.id(), s);
    return keep(all);
}

void PlayHistory::forget() { QFile::remove(historyPath()); }

} // namespace kumori
