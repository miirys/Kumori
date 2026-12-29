#include "stream/webrtc/WebRtcEngine.h"

#include "core/Thread.h"
#include "stream/RemoteInput.h"
#include "stream/Rumble.h"
#include "stream/media/AudioOut.h"
#include "stream/webrtc/RtpVideo.h"
#include "stream/webrtc/Signaling.h"

#include <QJsonDocument>
#include <QLoggingCategory>
#include <QTcpSocket>
#include <QtConcurrentRun>

#include <rtc/rtc.hpp>

#include <algorithm>
#include <condition_variable>

Q_LOGGING_CATEGORY(webLog, "kumori.webrtc")

namespace kumori {

using namespace Qt::StringLiterals;
using Clock = std::chrono::steady_clock;

static View viewOf(const rtc::binary& b) { return {reinterpret_cast<const std::uint8_t*>(b.data()), b.size()}; }

// ---- Input ----

class WebRtcLink final : public InputLink {
public:
    Route route() const override { return Route::WebRtc; }
    int protocolVersion() const override { return m_version; }
    std::uint64_t clockMicros() const override { return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count()); }

    bool send(Lane lane, View message) override
    {
        std::shared_ptr<rtc::DataChannel> channel;
        {
            std::scoped_lock hold(m_lock);
            channel = lane == Lane::Ordered ? m_ordered : m_loose;
            if (lane != Lane::Ordered && (!channel || !channel->isOpen())) channel = m_ordered;
        }
        if (!channel || !channel->isOpen()) return false;
        try {
            channel->send(reinterpret_cast<const rtc::byte*>(message.data()), message.size());
            return true;
        } catch (const std::exception&) {
            return false; // it closed in between
        }
    }

    bool sendCommand(Lane, std::uint16_t, View) override { return false; }

    void onCursor(CursorHandler handler) override { m_cursors.listen(std::move(handler)); }
    bool pointerSeen() const override { return m_cursors.seen(); }
    void cursor(View message) { m_cursors.take(CursorSource::Channel, message); }

    void setChannels(std::shared_ptr<rtc::DataChannel> ordered, std::shared_ptr<rtc::DataChannel> loose)
    {
        std::scoped_lock hold(m_lock);
        m_ordered = std::move(ordered);
        m_loose = std::move(loose);
    }
    void setVersion(int v) { m_version = v; }

private:
    std::atomic<int> m_version{0};
    std::mutex m_lock;
    std::shared_ptr<rtc::DataChannel> m_ordered, m_loose;
    CursorInbox m_cursors;
};

// ---- Pictures and sound ----

// Sees every media packet before libdatachannel sorts them by track, and takes them all.
class WebRtcMedia final : public rtc::MediaHandler {
public:
    WebRtcMedia(const EngineConfig& c, const sdp::Offer& o)
        : m_audioPayload(o.audioPayload),
          m_video({o.codec, o.payload, o.resend, o.feedbackExtension, o.wantsBitrate, c.kbps},
                  [this](AccessUnit u) {
                      ++m_frames;
                      m_decoder.submit(std::move(u));
                  },
                  [this](Bytes b) { report(std::move(b)); }),
          m_decoder(o.codec, QSize(c.mode.width, c.mode.height), c.feed), m_volume(c.volume)
    {
        m_decoder.onKeyframeNeeded = [this] { m_video.askForKeyframe(); };
        m_chase = std::thread([this] { chase(); });
    }

    ~WebRtcMedia() override
    {
        {
            std::scoped_lock hold(m_lock);
            m_quit = true;
            m_wake.notify_all();
        }
        m_chase.join();
    }

    void incoming(rtc::message_vector& messages, const rtc::message_callback&) override
    {
        // The library's own thread, which reads the socket. It goes ahead like those of the native route.
        thread_local const bool hurried = (hurryThread(), true);
        (void)hurried;
        const auto now = Clock::now();
        for (const auto& m : messages) {
            const View v = viewOf(*m);
            if (v.size() < 8) continue;
            // Reports share the port with media and sit in a range of types media leaves free.
            const int type = v[1];
            if (type >= 192 && type <= 223) m_video.senderReport(v, now);
            else if ((type & 0x7f) == m_audioPayload) sound(v);
            else m_video.packet(v, now);
        }
        messages.clear();
    }

    void setTrack(std::shared_ptr<rtc::Track> t)
    {
        std::scoped_lock hold(m_lock);
        m_track = std::move(t);
    }
    void setRtt(double ms) { m_rtt = ms; }
    double rtt() const { return m_rtt; }
    void setVolume(float volume)
    {
        std::scoped_lock hold(m_lock);
        m_volume = volume;
        if (m_audio) m_audio->setVolume(volume);
    }
    void askForKeyframe() { m_video.askForKeyframe(); }
    const VideoDecoder& decoder() const { return m_decoder; }
    RtpVideo::Counters counters() const { return m_video.counters(); }
    qint64 frames() const { return m_frames; }

private:
    void sound(View rtp)
    {
        Reader r(rtp);
        const auto b0 = r.u8();
        r.skip(1);
        const auto sequence = r.be<std::uint16_t>();
        r.skip(8 + (b0 & 0x0f) * 4);
        if (b0 & 0x10) {
            r.skip(2);
            r.skip(r.be<std::uint16_t>() * 4u);
        }
        View payload = r.rest();
        if (!r.ok() || payload.empty()) return;
        if (b0 & 0x20) payload = payload.first(payload.size() - std::min<std::size_t>(payload.back(), payload.size()));
        std::scoped_lock hold(m_lock);
        if (m_audio && !payload.empty()) m_audio->push(sequence, payload);
    }

    void report(Bytes b)
    {
        std::shared_ptr<rtc::Track> track;
        {
            std::scoped_lock hold(m_trackLock);
            track = m_sendTrack;
        }
        if (!track || !track->isOpen()) return;
        try {
            track->send(reinterpret_cast<const rtc::byte*>(b.data()), b.size());
        } catch (const std::exception&) { // closed in between
        }
    }

    void chase()
    {
        nameStreamThread("kumori-web");
        // Opening the sound device can take a moment, so it happens here.
        std::unique_lock hold(m_lock);
        const float volume = m_volume;
        hold.unlock();
        auto audio = std::make_unique<AudioOut>(AudioLayout{}, volume);
        hold.lock();
        audio->setVolume(m_volume);
        m_audio = std::move(audio);
        while (!m_quit) {
            m_wake.wait_for(hold, std::chrono::milliseconds(4));
            {
                std::scoped_lock swap(m_trackLock);
                m_sendTrack = m_track;
            }
            hold.unlock();
            m_video.tick(Clock::now(), m_rtt);
            hold.lock();
        }
    }

    const int m_audioPayload;
    std::atomic<qint64> m_frames{0};
    std::atomic<double> m_rtt{-1};
    RtpVideo m_video;
    VideoDecoder m_decoder; // can ask the receiver for a keyframe until its thread stops
    std::mutex m_lock, m_trackLock;
    std::condition_variable m_wake;
    std::shared_ptr<rtc::Track> m_track, m_sendTrack;
    std::unique_ptr<AudioOut> m_audio;
    float m_volume;
    bool m_quit = false;
    std::thread m_chase;
};

// ---- The connection ----

WebRtcEngine::WebRtcEngine(const EngineConfig& c, QObject* parent) : StreamEngine(parent), m_config(c), m_link(std::make_shared<WebRtcLink>())
{
    m_wait.setSingleShot(true);
    m_gather.setSingleShot(true);
    connect(&m_wait, &QTimer::timeout, this, [this] { signInAgain(u"no answer in time"_s); });
    connect(&m_gather, &QTimer::timeout, this, &WebRtcEngine::sendAnswer);
    m_beat.setInterval(2000);
    connect(&m_beat, &QTimer::timeout, this, [this] {
        m_link->send(InputLink::Lane::Ordered, Writer().le(std::uint32_t(2)));
    });
    connect(&m_ruler, &QTimer::timeout, this, &WebRtcEngine::measure);
}

WebRtcEngine::~WebRtcEngine() { close().waitForFinished(); }

std::shared_ptr<InputLink> WebRtcEngine::input() { return m_link; }

void WebRtcEngine::start()
{
    m_clock.start();
    emit progress(u"Connecting to the rig"_s);
    signIn();
}

void WebRtcEngine::fail(const QString& words, const QString& detail)
{
    if (m_over) return;
    m_over = true;
    m_ruler.stop();
    m_wait.stop();
    m_gather.stop();
    emit stopped(words, detail, Ending::Broken);
}

// Signs in to the session's signalling server and waits for the rig's offer. If the socket closes
// first, it signs in again under a new name.
void WebRtcEngine::signIn()
{
    if (m_config.session.signalingUrl.isEmpty()) {
        QMetaObject::invokeMethod(this, [this] { fail(u"The rig didn\u2019t say where to connect. Try again."_s, u"no signalling address"_s); }, Qt::QueuedConnection);
        return;
    }
    if (m_signaling) m_signaling->deleteLater();
    ++m_signIns;
    auto* s = m_signaling = new Signaling(m_config.session.id, u"%1x%2"_s.arg(m_config.mode.width).arg(m_config.mode.height), this);
    connect(s, &Signaling::opened, this, [this, s] {
        m_server = s->server();
        m_serverPort = s->port();
        m_ruler.start(1000);
        emit progress(u"Waiting for the rig"_s);
    });
    connect(s, &Signaling::offered, this, [this, s](const QString& sdp, const QString& insisted) {
        if (s != m_signaling || m_answered || m_over) return;
        m_answered = true;
        m_insisted = insisted;
        m_wait.stop();
        emit rigAnswered();
        answer(sdp);
    });
    connect(s, &Signaling::candidate, this, [this, s](const QString& c, const QString& mid) {
        if (s != m_signaling) return;
        if (!m_pc) {
            m_early.append({c, mid});
            return;
        }
        try {
            m_pc->addRemoteCandidate(rtc::Candidate(c.toStdString(), mid.toStdString()));
        } catch (const std::exception& e) {
            qCDebug(webLog, "a candidate was not taken: %s", e.what());
        }
    });
    connect(s, &Signaling::closed, this, [this, s](const QString& why) {
        // Once the answer is out the media carries on without signalling.
        if (s != m_signaling || m_answerSent || m_over) return;
        signInAgain(why);
    });
    s->open(m_config.session.signalingUrl, m_config.session.signalingQuery, m_config.session.signalingProtocols);
    m_wait.start(std::max<qint64>(1000, SignalingPolicy().preOfferMs - m_clock.elapsed()));
}

void WebRtcEngine::signInAgain(const QString& why)
{
    const SignalingPolicy policy;
    m_wait.stop();
    if (m_answered) {
        // The rig offers once, so a socket lost after the offer cannot be made up for.
        fail(u"The rig closed the connection. Try again."_s, why);
        return;
    }
    if (m_signIns >= policy.maxSignIns || m_clock.elapsed() + policy.pauseMs >= policy.preOfferMs) {
        fail(u"The rig didn\u2019t start the stream. Try again in a moment."_s, why);
        return;
    }
    emit progress(u"Reconnecting to the rig"_s);
    QTimer::singleShot(policy.pauseMs, this, [this] { if (!m_over && !m_answered) signIn(); });
}

Codec WebRtcEngine::pick(const QSet<int>& offered) const
{
    const auto has = [&](Codec c) { return offered.contains(int(c)); };
    if (m_config.codec == u"h264" && has(Codec::H264)) return Codec::H264;
    if (m_config.codec == u"hevc" && has(Codec::Hevc)) return Codec::Hevc;
    if (m_config.codec == u"av1" && has(Codec::Av1)) return Codec::Av1;
    for (const Codec c : hardware::preferred({m_config.mode.width, m_config.mode.height}, m_config.mode.fps)) if (has(c)) return c;
    for (const Codec c : {Codec::H264, Codec::Hevc, Codec::Av1}) if (has(c)) return c;
    return Codec::H264;
}

void WebRtcEngine::answer(const QString& raw)
{
    emit progress(u"Setting up the stream"_s);
    const auto& session = m_config.session;
    m_offer = sdp::prepare(raw, session.mediaHost.isEmpty() ? session.serverHost : session.mediaHost, pick(sdp::offeredCodecs(raw)));
    if (m_offer.payload < 0) {
        fail(u"Couldn\u2019t set up the stream. Try again."_s, u"no video in the offer"_s);
        return;
    }
    static const bool quiet = [] {
        rtc::InitLogger(rtc::LogLevel::Warning, [](rtc::LogLevel, std::string) {}); // it can name addresses
        rtc::SctpSettings sctp;
        sctp.delayedSackTime = std::chrono::milliseconds(20);
        sctp.minRetransmitTimeout = std::chrono::milliseconds(50);
        rtc::SetSctpSettings(sctp);
        return true;
    }();
    Q_UNUSED(quiet)

    rtc::Configuration config;
    config.disableAutoNegotiation = true;
    config.enableIceTcp = true;
    for (const auto& server : session.ice) {
        for (const QString& url : server.urls) {
            try {
                rtc::IceServer ice(url.toStdString());
                ice.username = server.username.toStdString();
                ice.password = server.credential.toStdString();
                config.iceServers.push_back(std::move(ice));
            } catch (const std::exception&) { // a kind of address the library does not know
            }
        }
    }
    if (config.iceServers.empty()) {
        config.iceServers.emplace_back("stun:s1.stun.gamestream.nvidia.com:19308");
        config.iceServers.emplace_back("stun:stun.l.google.com:19302");
    }

    try {
        m_pc = std::make_shared<rtc::PeerConnection>(config);
        m_media = std::make_shared<WebRtcMedia>(m_config, m_offer);
        m_pc->setMediaHandler(m_media);
        m_pc->onTrack([media = std::weak_ptr(m_media)](std::shared_ptr<rtc::Track> t) {
            if (t->description().type() == "video") if (const auto m = media.lock()) m->setTrack(std::move(t));
        });
        m_pc->onGatheringStateChange([this](rtc::PeerConnection::GatheringState s) {
            if (s == rtc::PeerConnection::GatheringState::Complete) QMetaObject::invokeMethod(this, &WebRtcEngine::sendAnswer, Qt::QueuedConnection);
        });
        m_pc->onStateChange([this](rtc::PeerConnection::State s) {
            QMetaObject::invokeMethod(this, [this, s] {
                using State = rtc::PeerConnection::State;
                if (s == State::Connected) {
                    m_connected = true;
                    emit progress(u"Starting the video"_s);
                } else if (s == State::Failed || (s == State::Closed && m_connected)) {
                    fail(m_connected ? u"The connection to the rig was lost. Check your network and try again."_s : u"No video arrived from the rig. Your network may be blocking the stream."_s,
                         m_connected ? u"connection lost"_s : u"no way through"_s);
                }
            }, Qt::QueuedConnection);
        });
        m_pc->onDataChannel([this](std::shared_ptr<rtc::DataChannel> c) {
            if (c->label() != "control_channel") return;
            QMetaObject::invokeMethod(this, [this, c] { m_control = c; }, Qt::QueuedConnection);
            c->onMessage([this](rtc::message_variant m) {
                const QByteArray text = std::holds_alternative<std::string>(m) ? QByteArray::fromStdString(std::get<std::string>(m))
                                                                                : QByteArray(reinterpret_cast<const char*>(std::get<rtc::binary>(m).data()), qsizetype(std::get<rtc::binary>(m).size()));
                const QJsonObject said = QJsonDocument::fromJson(text).object();
                if (const auto o = said[u"customMessage"_s].toObject(); !o.isEmpty()) QMetaObject::invokeMethod(this, [this, o] { emit told(o); }, Qt::QueuedConnection);
                const QJsonValue left = said[u"timerNotification"_s].toObject()[u"secondsLeft"_s];
                if (left.isDouble() && left.toInt() >= 0) QMetaObject::invokeMethod(this, [this, s = left.toInt()] { emit timeWarning(s); }, Qt::QueuedConnection);
            });
        });

        // The input channels come before the answer, so they are part of it.
        m_ordered = m_pc->createDataChannel("input_channel_v1");
        rtc::DataChannelInit loose;
        loose.reliability.unordered = true;
        loose.reliability.maxPacketLifeTime = std::chrono::milliseconds(m_offer.partialMs);
        m_link->setChannels(m_ordered, m_pc->createDataChannel("input_channel_partially_reliable", loose));
        m_ordered->onMessage([this](rtc::message_variant m) {
            if (!std::holds_alternative<rtc::binary>(m)) return;
            const auto& b = std::get<rtc::binary>(m);
            QMetaObject::invokeMethod(this, [this, bytes = QByteArray(reinterpret_cast<const char*>(b.data()), qsizetype(b.size()))] { heard(bytes); }, Qt::QueuedConnection);
        });
        // A client that opens this one is sent the pointer's shape and left to draw it.
        m_cursors = m_pc->createDataChannel("cursor_channel");
        m_cursors->onMessage([link = std::weak_ptr(m_link)](rtc::message_variant m) {
            const auto l = link.lock();
            if (!l) return;
            if (const auto* b = std::get_if<rtc::binary>(&m)) l->cursor(viewOf(*b));
            else if (const auto* t = std::get_if<std::string>(&m)) l->cursor({reinterpret_cast<const std::uint8_t*>(t->data()), t->size()});
        });

        m_pc->setRemoteDescription(rtc::Description(m_offer.text.toStdString(), rtc::Description::Type::Offer));
        for (const auto& [c, mid] : std::exchange(m_early, {})) {
            try {
                m_pc->addRemoteCandidate(rtc::Candidate(c.toStdString(), mid.toStdString()));
            } catch (const std::exception&) {
            }
        }
        // A server that tells this computer its outside address answers at once or not at all. The
        // rig learns that address from our first packet anyway, so a silent one is not waited out.
        m_gather.start(1200);
        m_pc->setLocalDescription(rtc::Description::Type::Answer);
    } catch (const std::exception& e) {
        fail(u"Couldn\u2019t set up the stream. Try again."_s, u"negotiation failed: "_s + QString::fromUtf8(e.what()).left(120));
    }
}

void WebRtcEngine::sendAnswer()
{
    if (m_answerSent || m_over || !m_pc) return;
    const auto local = m_pc->localDescription();
    if (!local) return;
    m_answerSent = true;
    m_gather.stop();
    const QString text = sdp::answer(QString::fromStdString(std::string(*local)), m_config.kbps);
    m_signaling->sendAnswer(text, sdp::insisted(sdp::companion(m_config.mode, m_config.kbps, m_offer.codec, m_offer.partialMs, text), m_insisted));
    // The rig may never send candidates of its own. The session says where it listens.
    const auto& s = m_config.session;
    if (const QString ip = sdp::publicIp(s.mediaHost); s.mediaPort > 0 && !s.mediaHost.isEmpty()) {
        const QString host = ip.isEmpty() ? s.mediaHost : ip;
        const QString tail = m_offer.ufrag.isEmpty() ? QString() : u" generation 0 ufrag "_s + m_offer.ufrag;
        const auto mid = m_pc->remoteDescription() ? m_pc->remoteDescription()->bundleMid() : std::string("0");
        for (const QString& c : {u"candidate:1 1 udp 2130706431 %1 %2 typ host"_s, u"candidate:2 1 tcp 1518149375 %1 %2 typ host tcptype passive"_s}) {
            try {
                m_pc->addRemoteCandidate(rtc::Candidate((c.arg(host).arg(s.mediaPort) + tail).toStdString(), mid));
            } catch (const std::exception& e) {
                qCDebug(webLog, "the rig's address was not taken: %s", e.what());
            }
        }
    }
}

// The way to the rig and back, which is how long its server takes to accept a connection. The media
// connection's own figure counts how long the rig waits before it acknowledges, which is many times
// the real distance, and a rig may close a WebSocket that is pinged. The least of the last few
// answers leaves out the ones this thread was slow to read.
void WebRtcEngine::measure()
{
    if (m_over || m_server.isNull()) return;
    auto* door = new QTcpSocket(this);
    QElapsedTimer clock;
    clock.start();
    connect(door, &QTcpSocket::connected, this, [this, door, clock] {
        m_echoes.push_back(double(clock.nsecsElapsed()) / 1e6);
        if (m_echoes.size() > 4) {
            m_echoes.pop_front();
            m_ruler.setInterval(5000);
        }
        if (m_media) m_media->setRtt(*std::ranges::min_element(m_echoes));
        door->abort();
        door->deleteLater();
    });
    connect(door, &QTcpSocket::errorOccurred, door, &QObject::deleteLater);
    QTimer::singleShot(4000, door, &QObject::deleteLater);
    door->connectToHost(m_server, m_serverPort);
}

// The rig opens the input channel with its protocol version. After that it sends rumble.
void WebRtcEngine::heard(const QByteArray& message)
{
    const View v(reinterpret_cast<const std::uint8_t*>(message.constData()), std::size_t(message.size()));
    Reader r(v);
    const auto first = r.le<std::uint16_t>();
    if (!r.ok()) return;
    if (m_link->protocolVersion() == 0) {
        int version = 0;
        if (first == 526) version = v.size() >= 4 ? r.le<std::uint16_t>() : 2;
        else if (v[0] == 0x0e) version = first;
        if (version <= 0) return;
        m_link->setVersion(version);
        m_beat.start();
        // Rumble only comes to a client that asks for it.
        const Bytes haptics = Writer().le(std::uint32_t(13)).be(std::uint16_t(1)).take();
        m_link->send(InputLink::Lane::Ordered, version > 2 ? ri::lone(haptics, m_link->clockMicros()) : haptics);
        emit inputReady();
        return;
    }
    if (first != 0x010b) return;
    auto events = readRumble(r.rest());
    if (events.empty()) {
        r.skip(2); // the native route's form, with the length of the rest first
        events = readRumble(r.rest());
    }
    for (const auto& e : events) emit rumble(e.slot, e.low, e.high, e.ms);
}

void WebRtcEngine::setVolume(float volume)
{
    m_config.volume = volume;
    if (m_media) m_media->setVolume(volume);
}

void WebRtcEngine::requestKeyframe()
{
    if (m_media) m_media->askForKeyframe();
    if (m_signaling) m_signaling->askForKeyframe();
}

qint64 WebRtcEngine::packetsReceived() const
{
    return m_media ? m_media->counters().packets : 0;
}

StreamStats WebRtcEngine::stats()
{
    StatsMeter::Totals t;
    if (m_media) {
        const auto c = m_media->counters();
        t = {c.packets, c.bytes, c.lost, m_media->frames(), c.jitterMs, m_media->rtt()};
    }
    auto s = m_meter.read(m_config, t, m_media ? &m_media->decoder() : nullptr);
    s.codec = codecName(m_offer.codec);
    s.transport = u"WebRTC"_s;
    s.audio = u"Stereo"_s;
    return s;
}

QFuture<void> WebRtcEngine::close()
{
    m_over = true;
    m_wait.stop();
    m_gather.stop();
    m_beat.stop();
    m_ruler.stop();
    m_link->onCursor({});
    m_link->setVersion(0);
    m_link->setChannels({}, {});
    for (auto* c : {&m_ordered, &m_control, &m_cursors}) if (const auto channel = std::exchange(*c, {})) channel->resetCallbacks();
    // It may be its own socket that brought us here, and that still has to finish what it was saying.
    if (auto* s = std::exchange(m_signaling, nullptr)) {
        s->disconnect(this);
        s->deleteLater();
    }
    if (!m_pc) return QtFuture::makeReadyVoidFuture();
    m_pc->resetCallbacks();
    // Closing waits for the network threads, so it is not done on the interface's.
    return QtConcurrent::run([pc = std::move(m_pc), media = std::move(m_media)]() mutable {
        pc->close();
        for (int i = 0; i < 40 && pc->state() != rtc::PeerConnection::State::Closed; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        pc->setMediaHandler(nullptr);
        pc.reset();
        media.reset();
    });
}

} // namespace kumori
