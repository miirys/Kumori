#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace kumori {

// Plays one short film from memory, at its own speed and from start to end. For the ads in a free
// plan's queue: there is no way to skip in it or to speed it up.
class AdPlayer : public QObject {
    Q_OBJECT

public:
    // Played on a thread of its own as soon as this is made. The sound comes up over a second or two.
    AdPlayer(QByteArray film, float volume, QObject* parent = nullptr);
    ~AdPlayer() override;

    void setPaused(bool on);
    void setVolume(float volume) { m_volume = volume; }
    double seconds() const { return m_seconds; }   // how long it is
    double position() const { return m_position; } // and how far the picture has come
    QImage picture() const;

signals:
    // From the thread it plays on.
    void started();
    void pictureChanged();
    void finished();
    void failed();

private:
    struct Film;
    void run();
    bool play(Film& f);
    // Waits until the film has come this far, and through any pause. False when it is to stop.
    bool until(double at, const Film& f);
    double played();

    const QByteArray m_film;
    std::atomic<float> m_volume;
    std::atomic<double> m_seconds{0}, m_position{0};
    mutable std::mutex m_lock;
    std::condition_variable m_wake;
    bool m_quit = false, m_paused = false;
    std::chrono::steady_clock::time_point m_since{};
    double m_before = 0; // seconds played up to `m_since`
    QImage m_picture;
    std::thread m_thread;
};

} // namespace kumori
