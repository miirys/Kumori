#pragma once

#include "stream/Engine.h"
#include "stream/StatsMeter.h"
#include "stream/webrtc/Sdp.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QTimer>

#include <deque>

namespace rtc {
class DataChannel;
class PeerConnection;
}

namespace kumori {

class Signaling;
class WebRtcLink;
class WebRtcMedia;

// The browser route: a WebRTC connection like the one play.geforcenow.com makes. Every membership
// and every network can use it, up to 1440p at 120.
class WebRtcEngine final : public StreamEngine {
    Q_OBJECT

public:
    WebRtcEngine(const EngineConfig& c, QObject* parent);
    ~WebRtcEngine() override;

    void start() override;
    QFuture<void> close() override;
    void setVolume(float volume) override;
    void requestKeyframe() override;
    std::shared_ptr<InputLink> input() override;
    StreamStats stats() override;
    qint64 packetsReceived() const override;

private:
    void signIn();
    void signInAgain(const QString& why);
    void answer(const QString& offer);
    void sendAnswer();
    void heard(const QByteArray& message);
    void measure();
    void fail(const QString& words, const QString& detail);
    Codec pick(const QSet<int>& offered) const;

    EngineConfig m_config;
    std::shared_ptr<rtc::PeerConnection> m_pc;
    std::shared_ptr<WebRtcLink> m_link;
    std::shared_ptr<WebRtcMedia> m_media;
    std::shared_ptr<rtc::DataChannel> m_ordered, m_control, m_cursors;
    Signaling* m_signaling = nullptr;
    sdp::Offer m_offer;
    QString m_insisted; // settings from the rig that go over ours
    QList<std::pair<QString, QString>> m_early; // candidates that came before the offer
    QElapsedTimer m_clock;
    QTimer m_wait, m_gather, m_beat;
    StatsMeter m_meter;
    // The rig's server, and how long it took to answer the last few times, in milliseconds.
    QHostAddress m_server;
    quint16 m_serverPort = 0;
    std::deque<double> m_echoes;
    QTimer m_ruler;
    int m_signIns = 0;
    bool m_answerSent = false, m_connected = false, m_over = false;
};

} // namespace kumori
