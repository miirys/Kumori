#pragma once

#include "gfn/Ads.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QNetworkReply;

namespace kumori {

class AdPlayer;
class Settings;

// The ads in the queue of a free plan: fetches each, plays it from start to end, and keeps what is
// to be reported about it. While the window can't be seen it stands still.
class AdBreak : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_PROPERTY(bool showing READ showing NOTIFY changed)
    Q_PROPERTY(bool held READ held NOTIFY changed) // the queue stands still until it is over
    Q_PROPERTY(int left READ left NOTIFY leftChanged) // seconds
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)

public:
    explicit AdBreak(Settings* settings, QObject* parent = nullptr);
    ~AdBreak() override;

    bool showing() const { return m_showing; }
    bool held() const { return m_held; }
    int left() const { return m_left; }
    bool muted() const;
    void setMuted(bool on);
    QImage picture() const;

    // What the service says now. Starts the next ad when there is one.
    void follow(const QueueAds& ads);
    // At once, with its sound. Nothing more is reported.
    void stop();
    bool unsent() const { return m_watch.waiting(); }
    QList<AdUpdate> take() { return m_watch.take(); }
    void giveBack(const QList<AdUpdate>& updates) { m_watch.giveBack(updates); }
    void play(const QString& id, const QByteArray& film);

    std::function<void()> onReport;
    std::function<bool()> seen; // whether the window is there to be looked at

signals:
    void changed();
    void leftChanged();
    void mutedChanged();
    void pictureChanged();

private:
    void next();
    void fetch(const QueueAd& ad);
    void over(bool whole);
    void tick();
    void close();
    float volume() const;
    AdWatch::Time now() const;
    void report() { if (onReport && unsent()) onReport(); }

    Settings* m_settings;
    AdWatch m_watch;
    AdPlayer* m_player = nullptr;
    QPointer<QNetworkReply> m_reply;
    QElapsedTimer m_clock;
    QTimer m_tick;
    QString m_id;
    bool m_showing = false, m_held = false;
    int m_left = 0;
};

} // namespace kumori
