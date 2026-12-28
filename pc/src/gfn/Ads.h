#pragma once

#include "core/Json.h"

#include <QList>
#include <QStringList>
#include <QString>

#include <optional>
#include <utility>

// The ads of a free plan's queue: what the service lists, and what it is told about each. Only what
// really happened is reported. An ad counts as watched when its picture ran to the end.
namespace kumori {

struct QueueAd {
    QString id;
    QString media;      // a file Kumori can play, or empty
    double seconds = 0; // by the service; the file itself knows better
    bool over = false;  // finished or called off, by the service's account of it
    bool operator==(const QueueAd&) const = default;
};

struct QueueAds {
    bool required = false;
    bool paused = false;      // the queue stands still until an ad has been watched
    int graceSeconds = 0;     // how long the service waits for that
    bool browserOnly = false; // from a provider whose ads come with code that only runs in a browser
    QList<QueueAd> list;

    static QueueAds from(const J& session);
};

struct AdUpdate {
    enum Action { Start = 1, Pause, Resume, Finish, Cancel };
    QString id;
    Action action = Start;
    qint64 at = 0; // seconds since 1970
    qint64 watchedMs = 0, pausedMs = 0;
    bool operator==(const AdUpdate&) const = default;
};

QJsonObject adBody(const QList<AdUpdate>& updates);

// Follows one ad at a time. Every step is only possible from the one before it, and time is counted
// from a clock that is handed in, so that a test can hand in its own.
class AdWatch {
public:
    struct Time {
        qint64 ms = 0;      // of a clock that never jumps
        qint64 seconds = 0; // since 1970
    };

    void offer(const QList<QueueAd>& ads);
    // The ad to play now, when none is on.
    std::optional<QueueAd> next() const;
    bool on() const { return m_state != State::None; }
    bool playing() const { return m_state == State::Playing; }

    bool start(const QString& id, Time now);
    bool pause(Time now);
    bool resume(Time now);
    bool finish(Time now);
    // Of the one that is on, or of one that never came on.
    bool cancel(const QString& id, Time now);

    QList<AdUpdate> take() { return std::exchange(m_updates, {}); }
    // Those that didn't get through, to go before any newer ones.
    void giveBack(const QList<AdUpdate>& updates) { m_updates = updates + m_updates; }
    bool waiting() const { return !m_updates.isEmpty(); }

private:
    enum class State { None, Playing, Paused };
    void count(Time now);
    void say(const QString& id, AdUpdate::Action action, Time now);

    State m_state = State::None;
    QString m_id;
    qint64 m_since = 0, m_watched = 0, m_paused = 0;
    QStringList m_over;
    QList<QueueAd> m_ads;
    QList<AdUpdate> m_updates;
};

} // namespace kumori
