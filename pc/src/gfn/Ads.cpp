#include "gfn/Ads.h"

#include <QUrl>

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

// Of the forms an ad comes in, the one that is a plain file: MP4 with H.264 and AAC.
static QString playable(const J& ad)
{
    QString out;
    for (const auto& f : ad["adMediaFiles"].array()) {
        const QUrl url(f["mediaFileUrl"].string(), QUrl::StrictMode);
        if (url.scheme() != u"https" || url.host().isEmpty()) continue;
        if (f["encodingProfile"].string().startsWith(u"mp4"_s, Qt::CaseInsensitive)) return url.toString(QUrl::FullyEncoded);
        if (out.isEmpty() && url.path().endsWith(u".mp4"_s, Qt::CaseInsensitive)) out = url.toString(QUrl::FullyEncoded);
    }
    return out;
}

QueueAds QueueAds::from(const J& s)
{
    QueueAds out;
    out.required = s["sessionAdsRequired"].isTrue() || s["isAdsRequired"].isTrue() || s["sessionProgress"]["isAdsRequired"].isTrue();
    out.paused = s["opportunity"]["queuePaused"].isTrue();
    out.graceSeconds = int(s["opportunity"]["gracePeriodSeconds"].integer().value_or(0));
    out.browserOnly = s["adProvider"].integer().value_or(0) == 1;
    for (const auto& a : s["sessionAds"].array()) {
        QueueAd ad{a["adId"].string(), playable(a), a["adLengthInSeconds"].number().value_or(0)};
        if (ad.id.isEmpty()) continue;
        const auto state = a["adState"].integer().value_or(0);
        ad.over = state == 5 || state == 6;
        out.list << ad;
    }
    return out;
}

QJsonObject adBody(const QList<AdUpdate>& updates)
{
    QJsonArray list;
    for (const auto& u : updates) {
        QJsonObject o{{u"adId"_s, u.id}, {u"adAction"_s, int(u.action)}, {u"clientTimestamp"_s, u.at}, {u"watchedTimeInMs"_s, u.watchedMs}, {u"pausedTimeInMs"_s, u.pausedMs}};
        if (u.action == AdUpdate::Cancel) o[u"cancelReason"_s] = u"error"_s;
        list << o;
    }
    return {{u"action"_s, 6}, {u"adUpdates"_s, list}};
}

void AdWatch::offer(const QList<QueueAd>& ads)
{
    m_ads = ads;
}

std::optional<QueueAd> AdWatch::next() const
{
    if (on()) return {};
    for (const auto& a : m_ads) if (!a.over && !m_over.contains(a.id)) return a;
    return {};
}

void AdWatch::count(Time now)
{
    (m_state == State::Paused ? m_paused : m_watched) += std::max<qint64>(0, now.ms - m_since);
    m_since = now.ms;
}

void AdWatch::say(const QString& id, AdUpdate::Action action, Time now) { m_updates << AdUpdate{id, action, now.seconds, m_watched, m_paused}; }

bool AdWatch::start(const QString& id, Time now)
{
    if (on() || id.isEmpty() || m_over.contains(id)) return false;
    m_state = State::Playing;
    m_id = id;
    m_since = now.ms;
    m_watched = m_paused = 0;
    say(id, AdUpdate::Start, now);
    return true;
}

bool AdWatch::pause(Time now)
{
    if (m_state != State::Playing) return false;
    count(now);
    m_state = State::Paused;
    say(m_id, AdUpdate::Pause, now);
    return true;
}

bool AdWatch::resume(Time now)
{
    if (m_state != State::Paused) return false;
    count(now);
    m_state = State::Playing;
    say(m_id, AdUpdate::Resume, now);
    return true;
}

bool AdWatch::finish(Time now)
{
    if (m_state != State::Playing) return false;
    count(now);
    m_state = State::None;
    m_over << m_id;
    say(m_id, AdUpdate::Finish, now);
    return true;
}

bool AdWatch::cancel(const QString& id, Time now)
{
    if (id.isEmpty() || m_over.contains(id) || (on() && id != m_id)) return false;
    if (on()) count(now);
    else m_watched = m_paused = 0;
    m_state = State::None;
    m_over << id;
    say(id, AdUpdate::Cancel, now);
    return true;
}

} // namespace kumori
