#pragma once

#include "gfn/Cloudmatch.h"
#include "stream/InputLink.h"

#include <QFuture>
#include <QJsonObject>
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <memory>

namespace kumori {

class PictureFeed;

struct StreamStats {
    Q_GADGET
    QML_VALUE_TYPE(streamStats)
    Q_PROPERTY(int width MEMBER width)
    Q_PROPERTY(int height MEMBER height)
    Q_PROPERTY(int targetFps MEMBER targetFps)
    Q_PROPERTY(double fps MEMBER fps)
    Q_PROPERTY(double decodedFps MEMBER decodedFps)
    Q_PROPERTY(double refreshHz MEMBER refreshHz)
    Q_PROPERTY(double rttMs MEMBER rttMs)
    Q_PROPERTY(double jitterMs MEMBER jitterMs)
    Q_PROPERTY(double decodeMs MEMBER decodeMs)
    Q_PROPERTY(double mbps MEMBER mbps)
    Q_PROPERTY(double lossPct MEMBER lossPct)
    Q_PROPERTY(double ageMs MEMBER ageMs)
    Q_PROPERTY(double longestMs MEMBER longestMs)
    Q_PROPERTY(int bits MEMBER bits)
    Q_PROPERTY(bool hdr MEMBER hdr)
    Q_PROPERTY(qlonglong dropped MEMBER framesDropped)
    Q_PROPERTY(qlonglong lost MEMBER packetsLost)
    Q_PROPERTY(qlonglong received MEMBER packetsReceived)
    Q_PROPERTY(QString codec MEMBER codec)
    Q_PROPERTY(QString decoder MEMBER decoder)
    Q_PROPERTY(QString transport MEMBER transport)
    Q_PROPERTY(QString audio MEMBER audio)
public:
    int width = 0, height = 0, targetFps = 0;
    // Negative while unknown.
    double fps = -1, shownFps = -1, decodedFps = -1, refreshHz = -1;
    double rttMs = -1, jitterMs = -1, decodeMs = -1, mbps = -1, lossPct = -1;
    double ageMs = -1;     // from a picture's first packet to its drawing
    double longestMs = -1; // that a picture took to follow the one before, over the last seconds
    int bits = 0;          // of a colour in the pictures, 0 while unknown
    bool hdr = false;      // the pictures are in it
    qint64 framesDecoded = 0, framesShown = 0, framesDropped = 0;
    qint64 packetsReceived = 0, packetsLost = 0;
    qint64 framesWaited = 0; // that stood still for a packet to be sent again
    QString codec, decoder, transport, audio;
};

struct EngineConfig {
    CloudSession session;
    Mode mode;
    QString codec = QStringLiteral("auto"); // auto, h264, hevc, av1
    int kbps = 20000;
    bool deep = false; // ten bits, which the service has agreed to
    bool hdr = false;  // and HDR, which takes them
    int audioChannels = 2;
    double displayHz = 60;
    float volume = 1; // 0 is silence
    // How a native stream is started. When one way brings no picture, the next is tried: with
    // everything on one socket, as the Apple TV app has done it, and with what public accounts
    // recommend for two sockets.
    enum Way { OneSocket, AppleTv, TwoSockets, Ways };
    int way = OneSocket;
    bool tryWays = false; // the rig is to time a few ways before the game starts
    std::shared_ptr<PictureFeed> feed;
};

// One connection to a rig. The work happens on the engine's own threads; the signals arrive on
// the thread the engine was made on.
// How a stream came to its end: something broke, the rig put it on hold with the game still open,
// the game or the service is done with it, or another device has the game now.
enum class Ending { Broken, Paused, Over, Taken };

class StreamEngine : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void start() = 0;
    // Says goodbye to the rig and stops everything. The future is done when the rig has been told.
    virtual QFuture<void> close() = 0;
    virtual void setVolume(float volume) = 0;
    virtual void requestKeyframe() = 0;
    virtual std::shared_ptr<InputLink> input() = 0;
    virtual StreamStats stats() = 0;
    // For checking a quiet stream between samples of the statistics.
    virtual qint64 packetsReceived() const = 0;
    // The rig has hung up on this device, whatever else still works.
    virtual bool letGo() const { return false; }
    // It had the rig time several ways, and it is too early to say that the rig doesn't mind. When it fails
    // now, that says nothing against the mode, the codec or the route.
    virtual bool onTrial() const { return false; }
    // Another device has the session. From here on the rig is told nothing that could disturb it.
    void handOver() { m_handedOver = true; }

    // The rig answered: a WebRTC offer came, or the native handshake sent PLAY.
    bool answered() const { return m_answered; }

    static StreamEngine* make(const EngineConfig& c, QObject* parent);

signals:
    void progress(const QString& step);
    void rigAnswered();
    void inputReady();
    // A rig like this one keeps to the first way whatever is tried.
    void waysUseless();
    void rumble(int slot, double low, double high, int ms);
    void timeWarning(int seconds);
    // What a rig says beside the stream, as NVIDIA's app gets it: messageType, data and the like.
    void told(const QJsonObject& message);
    // `words` is for the player, `detail` for the log.
    void stopped(const QString& words, const QString& detail, kumori::Ending how);

protected:
    bool m_answered = false, m_handedOver = false;
};

} // namespace kumori
