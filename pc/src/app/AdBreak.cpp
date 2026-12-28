#include "app/AdBreak.h"

#include "core/Http.h"
#include "core/Settings.h"
#include "stream/media/AdPlayer.h"

#include <QDateTime>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <cmath>

namespace kumori {

using namespace Qt::StringLiterals;

static Q_LOGGING_CATEGORY(adLog, "kumori.ads")

static constexpr qint64 Largest = 128 << 20;

AdBreak::AdBreak(Settings* settings, QObject* parent) : QObject(parent), m_settings(settings)
{
    m_clock.start();
    m_tick.setInterval(200);
    connect(&m_tick, &QTimer::timeout, this, &AdBreak::tick);
}

AdBreak::~AdBreak() { close(); }

AdWatch::Time AdBreak::now() const { return {m_clock.elapsed(), QDateTime::currentSecsSinceEpoch()}; }

bool AdBreak::muted() const { return m_settings->value("adsMuted").toBool(); }

void AdBreak::setMuted(bool on)
{
    if (on == muted()) return;
    m_settings->keep("adsMuted", on);
    if (m_player) m_player->setVolume(volume());
    emit mutedChanged();
}

// Well under the game's own, as nobody asked for it.
float AdBreak::volume() const { return muted() ? 0 : float(std::min(m_settings->volume(), 100)) / 100 * 0.4f; }

QImage AdBreak::picture() const { return m_player ? m_player->picture() : QImage(); }

void AdBreak::follow(const QueueAds& ads)
{
    if (ads.paused != m_held) {
        m_held = ads.paused;
        emit changed();
    }
    m_watch.offer(ads.list);
    next();
}

void AdBreak::next()
{
    if (m_player || m_reply) return;
    while (const auto ad = m_watch.next()) {
        if (!ad->media.isEmpty()) return fetch(*ad);
        qCInfo(adLog) << "no film of this ad that can be played";
        m_watch.cancel(ad->id, now());
        report();
    }
}

void AdBreak::fetch(const QueueAd& ad)
{
    // Nothing about the account goes along.
    QNetworkRequest r{QUrl(ad.media)};
    r.setTransferTimeout(20000);
    r.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    r.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    auto* reply = http::manager()->get(r);
    m_reply = reply;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64 whole) { if (std::max(got, whole) > Largest) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id = ad.id] {
        reply->deleteLater();
        if (reply != m_reply) return;
        m_reply.clear();
        const QByteArray film = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        if (!film.isEmpty()) return play(id, film);
        qCInfo(adLog) << "ad not loaded, status" << reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() << reply->error();
        m_watch.cancel(id, now());
        report();
        next();
    });
}

void AdBreak::play(const QString& id, const QByteArray& film)
{
    m_id = id;
    m_player = new AdPlayer(film, volume(), this);
    // One that has been closed says nothing more, however late it is heard.
    const auto mine = [this, p = m_player](auto then) { return [this, p, then] { if (p == m_player) then(); }; };
    connect(m_player, &AdPlayer::started, this, mine([this] {
        m_watch.start(m_id, now());
        m_showing = true;
        tick();
        m_tick.start();
        emit changed();
        report();
    }), Qt::QueuedConnection);
    connect(m_player, &AdPlayer::pictureChanged, this, mine([this] { emit pictureChanged(); }), Qt::QueuedConnection);
    connect(m_player, &AdPlayer::finished, this, mine([this] { over(true); }), Qt::QueuedConnection);
    connect(m_player, &AdPlayer::failed, this, mine([this] { over(false); }), Qt::QueuedConnection);
}

void AdBreak::over(bool whole)
{
    if (!whole) qCInfo(adLog) << "ad not played to its end";
    // One that ended while it stood still goes on first: it was seen up to there.
    m_watch.resume(now());
    if (!whole || !m_watch.finish(now())) m_watch.cancel(m_id, now());
    close();
    emit changed();
    report();
    next();
}

void AdBreak::tick()
{
    if (!m_player) return;
    const bool there = !seen || seen();
    m_player->setPaused(!there);
    if (there ? m_watch.resume(now()) : m_watch.pause(now())) report();
    const int left = std::max(0, int(std::ceil(m_player->seconds() - m_player->position())));
    if (left == m_left) return;
    m_left = left;
    emit leftChanged();
}

void AdBreak::close()
{
    m_tick.stop();
    delete std::exchange(m_player, nullptr);
    m_showing = false;
}

void AdBreak::stop()
{
    onReport = {};
    if (auto* reply = m_reply.data()) {
        m_reply.clear();
        reply->abort();
    }
    const bool was = m_showing || m_held;
    close();
    m_watch = {};
    m_held = false;
    if (was) emit changed();
}

} // namespace kumori
