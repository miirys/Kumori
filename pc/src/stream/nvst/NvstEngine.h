#pragma once

#include "stream/Engine.h"
#include "stream/StatsMeter.h"
#include "stream/nvst/NvstRun.h"
#include "stream/nvst/PortRace.h"
#include "stream/nvst/Rtsps.h"

#include <QCoroTask>
#include <QElapsedTimer>
#include <QTimer>

namespace kumori {

class NvstLink;

// The native route, the way NVIDIA's own app connects: RTSP over a secure WebSocket to agree on the
// stream, a socket for the pictures and one for everything else. It carries what a browser
// connection cannot: 4K, the high frame rates and surround sound.
class NvstEngine final : public StreamEngine {
    Q_OBJECT

public:
    NvstEngine(const EngineConfig& c, QObject* parent);
    ~NvstEngine() override;

    void start() override;
    QFuture<void> close() override;
    void setVolume(float volume) override;
    void requestKeyframe() override;
    std::shared_ptr<InputLink> input() override;
    StreamStats stats() override;
    qint64 packetsReceived() const override { return m_run ? m_run->video().packetsReceived() : 0; }
    bool letGo() const override { return m_rtsps && m_rtsps->lost(); }
    bool onTrial() const override;

private:
    struct Refusal {
        int step = 0; // how far it got
        QString detail;
    };
    QCoro::Task<void> negotiate();
    // Nothing when the stream is on its way.
    QCoro::Task<std::optional<Refusal>> attempt(QUrl endpoint);
    std::unique_ptr<NvstRun> makeRun();
    void watch();
    void checkWays();
    void fail(const QString& words, const QString& detail, Ending how = Ending::Broken);
    Codec pick() const;
    void takeDown();

    EngineConfig m_config;
    const Codec m_codec;
    std::shared_ptr<NvstLink> m_link;
    std::unique_ptr<NvstRun> m_run;
    std::unique_ptr<PortRace> m_race; // until the sockets are needed
    std::vector<std::pair<int, std::unique_ptr<Udp>>> m_otherWays; // for the rig to time
    Rtsps* m_rtsps = nullptr;
    Rtsps::Headers m_common;
    QByteArray m_address;
    bool m_agreed = false; // the rig has a session to tear down
    QTimer m_watch;
    QElapsedTimer m_sincePicture, m_lived;
    qint64 m_seen = 0;
    int m_watched = 0; // seconds with new pictures
    bool m_live = false, m_over = false, m_trial = false, m_moved = false, m_kept = false;
    int m_proof = 0, m_played = 0; // for the log
    QString m_shape, m_way;
    StatsMeter m_meter;
    QFuture<void> m_down; // the threads ending; needs no event loop
};

} // namespace kumori
