#include "stream/nvst/NvstEngine.h"

#include "stream/RemoteInput.h"
#include "stream/Rumble.h"
#include "stream/nvst/Handshake.h"

#include <QCoroFuture>
#include <QCoroTimer>
#include <QHostAddress>
#include <QHostInfo>
#include <QLoggingCategory>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QtConcurrentRun>

namespace kumori {

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(nvstLog, "kumori.nvst")

// ---- Input ----

static constexpr std::uint16_t PointerInVideo = 0x308;

class NvstLink final : public InputLink {
public:
    Route route() const override { return Route::Nvst; }
    int protocolVersion() const override { return m_version; }
    std::uint64_t clockMicros() const override
    {
        std::shared_lock hold(m_lock);
        return m_run ? m_run->micros() : 0;
    }
    bool send(Lane, View) override { return false; }

    bool sendCommand(Lane lane, std::uint16_t code, View payload) override
    {
        std::shared_lock hold(m_lock);
        if (!m_run) return false;
        if (code == PointerInVideo && !payload.empty()) qCInfo(nvstLog) << "pointer in the video:" << int(payload[0]);
        const auto channel = lane == Lane::Ordered ? Bundle::Control : code == ri::PadEvent ? Bundle::Input : Bundle::LooseControl;
        // Movement that waits for a lost packet before it comes to the game as a jerk. So does a stick's.
        const auto how = channel == Bundle::Control || lane == Lane::Steps ? Bundle::InTurn : lane == Lane::Newest ? Bundle::Once : Bundle::AnyTurn;
        return m_run->bundle().command(channel, code, payload, how);
    }

    void onCursor(CursorHandler handler) override { m_cursors.listen(std::move(handler)); }
    bool pointerSeen() const override { return m_cursors.seen(); }
    void cursor(int generation, CursorSource source, View payload)
    {
        std::shared_lock hold(m_lock);
        if (generation != m_generation) return;
        // How each message begins, for the log.
        const QByteArray start = QByteArray(reinterpret_cast<const char*>(payload.data()), std::min<qsizetype>(qsizetype(payload.size()), 12)).toHex(' ');
        if (m_noted < 600 && std::exchange(m_lastStart, start) != start) {
            ++m_noted;
            qCInfo(nvstLog).noquote() << "pointer:" << (source == CursorSource::SystemCommand ? "10f" : "110") << "| bytes" << payload.size() << "|" << start;
        }
        m_cursors.take(source, payload);
    }

    void attach(NvstRun* run)
    {
        std::unique_lock hold(m_lock);
        m_run = run;
        if (!run) {
            ++m_generation;
            m_version = 0;
        }
    }
    int generation() const { return m_generation; }
    void setVersion(int generation, int v)
    {
        std::shared_lock hold(m_lock);
        if (generation == m_generation) m_version = v;
    }

private:
    std::atomic<int> m_version{0};
    int m_generation = 0;
    mutable std::shared_mutex m_lock;
    NvstRun* m_run = nullptr;
    CursorInbox m_cursors;
    QByteArray m_lastStart; // both only on the bundle's thread
    int m_noted = 0;
};

// ---- The engine ----

// How long after the first picture a stream that breaks on another way than the first is still put down to
// that, and one that the rig ends. That could as well be the game that is over, or another device.
static constexpr qint64 Settled = 30000, Mistaken = 5000;

NvstEngine::NvstEngine(const EngineConfig& c, QObject* parent) : StreamEngine(parent), m_config(c), m_codec(pick()), m_link(std::make_shared<NvstLink>())
{
    m_watch.setInterval(1000);
    connect(&m_watch, &QTimer::timeout, this, &NvstEngine::watch);
}

NvstEngine::~NvstEngine()
{
    // The application may be closing, so there may be no event loop left to wait with.
    m_over = true;
    if (m_rtsps && m_agreed && !m_handedOver) m_rtsps->sayAndLeave("TEARDOWN", m_address, m_common);
    takeDown();
    m_down.waitForFinished();
    delete std::exchange(m_rtsps, nullptr);
}

std::shared_ptr<InputLink> NvstEngine::input() { return m_link; }

Codec NvstEngine::pick() const
{
    if (m_config.codec == u"h264") return Codec::H264;
    if (m_config.codec == u"hevc") return Codec::Hevc;
    if (m_config.codec == u"av1") return Codec::Av1;
    // NVIDIA's own app has ten bits in HEVC. Whether the rigs do it in AV1 is not known.
    if (m_config.deep) return Codec::Hevc;
    auto best = hardware::preferred({m_config.mode.width, m_config.mode.height}, m_config.mode.fps);
    if (m_config.way == EngineConfig::AppleTv && !best.empty()) best.erase(best.begin()); // it had its chance
    return best.empty() ? Codec::H264 : best.front();
}

void NvstEngine::start()
{
    emit progress(u"Connecting to the rig"_s);
    negotiate();
}

void NvstEngine::fail(const QString& words, const QString& detail, Ending how)
{
    if (m_over) return;
    m_over = true;
    m_watch.stop();
    emit stopped(words, detail, how);
}

std::unique_ptr<NvstRun> NvstEngine::makeRun()
{
    // Each of these comes from one of the stream's threads. The engine outlives them all, because
    // it waits for them when it goes.
    const int generation = m_link->generation();
    const auto here = [this, generation](auto work) {
        QMetaObject::invokeMethod(this, [this, generation, work = std::move(work)] {
            if (!m_over && m_link->generation() == generation) work();
        }, Qt::QueuedConnection);
    };
    NvstRun::Events e;
    e.inputVersion = [this, here, generation](int version) {
        m_link->setVersion(generation, version);
        here([this] { emit inputReady(); });
    };
    e.cursor = [link = std::weak_ptr(m_link), generation](InputLink::CursorSource source, View payload) { if (const auto l = link.lock()) l->cursor(generation, source, payload); };
    e.rumble = [this, here](View payload) {
        for (const auto& r : readRumble(payload)) here([this, r] { emit rumble(r.slot, r.low, r.high, r.ms); });
    };
    e.timeLeft = [this, here](int seconds) { here([this, seconds] { emit timeWarning(seconds); }); };
    e.told = [this, here](const QJsonObject& message) { here([this, message] { emit told(message); }); };
    e.ended = [this, here](std::uint32_t why) {
        here([this, why] {
            if (!m_live) qCInfo(nvstLog).noquote() << "the rig ended it before a picture came:" << QString::number(why, 16) << "|" << m_shape;
            // Another client connected, or the account signed in somewhere else.
            if (onTrial() && (!m_live || m_lived.elapsed() < Mistaken)) fail(u"The rig ended the stream."_s, u"ended by the rig, %1, after several ports asked"_s.arg(why, 0, 16));
            else if (why == 0x8003001e || why == 0x80030016) fail(u"The session was taken over by another device."_s, u"taken over, %1"_s.arg(why, 0, 16), Ending::Taken);
            else if (why == 0x8003000e) fail(u"The rig paused the stream. Your game is still open, so try again to go back to it."_s, u"paused by the rig"_s, Ending::Paused);
            else fail(u"The rig ended the stream."_s, u"ended by the rig, %1"_s.arg(why, 0, 16), Ending::Over);
        });
    };
    e.failed = [this, here](const char* why) {
        here([this, detail = QString::fromUtf8(why)] {
            fail(m_live ? u"The connection to the rig was lost. Check your network and try again."_s : u"Couldn\u2019t set up the stream. Try again."_s, detail);
        });
    };
    return std::make_unique<NvstRun>(m_config, m_codec, std::move(e));
}

// ---- Agreeing on the stream ----

QCoro::Task<void> NvstEngine::negotiate()
{
    const QPointer self(this);
    co_await QCoro::sleepFor(0ms); // whoever started this has yet to finish doing so
    if (!self || m_over) co_return;
    Refusal furthest{-1, u"no address"_s};
    const QStringList endpoints = m_config.session.nativeEndpoints;
    for (const QString& e : endpoints) {
        const auto refused = co_await attempt(QUrl(e));
        if (!self || m_over) co_return;
        if (!refused) co_return;
        if (refused->step > furthest.step) furthest = *refused;
        if (m_rtsps && std::exchange(m_agreed, false)) m_rtsps->sayAndLeave("TEARDOWN", m_address, m_common);
        takeDown();
    }
    if (endpoints.isEmpty()) fail(u"The rig didn\u2019t say where to connect. Try again."_s, furthest.detail);
    else if (furthest.step <= 0) fail(u"Couldn\u2019t reach the rig. Your network may be blocking the stream."_s, furthest.detail);
    else fail(u"The rig didn\u2019t start the stream. Try again in a moment."_s, furthest.detail);
}

static std::string plainAddress(const QHostAddress& a)
{
    bool four = false;
    const quint32 ip = a.toIPv4Address(&four);
    return four ? QHostAddress(ip).toString().toStdString() : std::string();
}

static QByteArray randomText(int length)
{
    static constexpr char Letters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+/";
    QByteArray out(length, Qt::Uninitialized);
    for (char& c : out) c = Letters[QRandomGenerator::system()->bounded(64)];
    return out;
}

// Where rigs take a stream. The answer to SETUP says so for certain, but by then there is no time left
// to look for the best way there.
static int usualPort = 5004;

// The rig itself times this many more ways before the game starts, and the stream takes the best. About
// one in three was a fast one on the line this was made for. The log line "ways:" says what came of it.
static constexpr std::size_t OtherWays = 7;

QCoro::Task<std::optional<NvstEngine::Refusal>> NvstEngine::attempt(QUrl endpoint)
{
    const QPointer self(this);
    int step = 0;
    const auto refuse = [&step](const QString& why) { return std::optional(Refusal{step, why}); };
    const QString host = endpoint.host();
    if (host.isEmpty()) co_return refuse(u"no host in the address"_s);
    const int port = endpoint.port(322);
    const QByteArray place = (host + u':' + QString::number(port)).toUtf8();
    m_address = "rtsps://" + place;
    m_common = {{"X-GS-Version", "14.2"}, {"Host", place}, {"x-nv-sessionid", m_config.session.id.toUtf8()}};
    delete std::exchange(m_rtsps, nullptr);
    m_agreed = false;
    // Kept here as well: the one in the engine is replaced or gone after a wait.
    const QPointer<Rtsps> rtsps = m_rtsps = new Rtsps(this);
    const auto gone = [&] { return !self || m_over || !rtsps; };
    // The addresses and ports of a stream decide which of the provider's paths it takes, so the paths
    // are timed while the rest of this waits for the rig.
    m_race.reset();
    const auto towards = [this, rtsps](const QList<QHostAddress>& found) {
        if (!rtsps || m_over || m_race || m_run) return;
        for (const auto& a : found) {
            const Peer to = Peer::of(plainAddress(a), std::uint16_t(usualPort));
            if (!to.valid()) continue;
            m_race = std::make_unique<PortRace>();
            m_race->start(to);
            return;
        }
    };
    // Qt would ask for the name of an address first, which can take longer than all of the rest.
    if (const QHostAddress address(host); !address.isNull()) towards({address});
    else QHostInfo::lookupHost(host, this, [towards](const QHostInfo& found) { towards(found.addresses()); });
    const auto with = [this](Rtsps::Headers more) { return m_common + std::move(more); };

    try {
        co_await rtsps->open(endpoint, m_config.session.id);
        if (gone()) co_return refuse(u"called off"_s);
        step = 1;
        auto a = co_await rtsps->ask("OPTIONS", m_address, m_common, {}, 5000);
        if (gone()) co_return refuse(u"called off"_s);
        if (a.code != 200) co_return refuse(u"OPTIONS gave %1"_s.arg(a.code));

        step = 2;
        a = co_await rtsps->ask("DESCRIBE", m_address, with({{"Accept", "application/sdp"}, {"x-nv-abtesting", "2"}}));
        if (gone()) co_return refuse(u"called off"_s);
        const QByteArray session = a.headers.value("session").split(';').first().trimmed();
        if (a.code != 200 || session.isEmpty()) co_return refuse(u"DESCRIBE gave %1"_s.arg(a.code));
        const auto rig = nvst::readDescription(a.body);
        if (!rig.complete()) co_return refuse(u"the description is missing something"_s);
        if (!rig.knownLock) co_return refuse(u"the rig locks its pictures another way"_s);
        m_common.append({"Session", session});
        m_agreed = true;
        emit progress(u"Setting up the stream"_s);

        step = 3;
        m_run = makeRun();
        const auto race = std::move(m_race);
        if (!m_run->open(race ? race->take(m_config.tryWays ? OtherWays : 0) : nullptr)) co_return refuse(u"no sockets"_s);
        m_otherWays.clear();
        if (race) for (auto& o : race->others()) m_otherWays.emplace_back(o.number, std::move(o.socket));
        // Where nothing could be timed beforehand, any will do.
        for (int number = 101; m_config.tryWays && m_otherWays.size() < OtherWays; ++number) {
            auto socket = std::make_unique<Udp>();
            if (!socket->open(8 << 20)) break;
            m_otherWays.emplace_back(number, std::move(socket));
        }
        bool shared = rig.shared || m_config.way == EngineConfig::OneSocket;
        const int mine = shared ? m_run->bundle().port() : m_run->video().port();
        const QByteArray ports = "unicast;X-GS-ClientPort=" + QByteArray::number(mine) + '-' + QByteArray::number(mine + 1);
        // The rig lists "streamid=video/0" and is asked for "streamid=video/0/0". Older ones want
        // the name as it stands, or a whole address.
        static const QRegularExpression numbered(u"^streamid=video/[0-9]+$"_s);
        QByteArrayList names;
        if (numbered.match(QString::fromUtf8(rig.video)).hasMatch()) names << rig.video + "/0";
        names << rig.video;
        if (!rig.video.contains("://")) names << m_address + '/' + rig.video;
        bool set = false;
        for (const QByteArray& name : names) {
            for (const QByteArray& transport : shared ? QByteArrayList{ports, QByteArray()} : QByteArrayList{QByteArray(), ports}) {
                a = co_await rtsps->ask("SETUP", name, with({{"x-nv-ping", rig.pingVersion.isEmpty() ? "6" : rig.pingVersion}, {"Transport", transport}}));
                if (gone()) co_return refuse(u"called off"_s);
                if ((set = a.code == 200)) break;
            }
            if (set) break;
        }
        if (!set) co_return refuse(u"SETUP gave %1"_s.arg(a.code));

        static const QRegularExpression serverPort(u"X-GS-ServerPort=([0-9]+)(?:-([0-9]+))?"_s, QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression source(u"source=([^;\\s]+)"_s, QRegularExpression::CaseInsensitiveOption);
        const QString transport = QString::fromUtf8(a.headers.value("transport"));
        const auto at = serverPort.match(transport), from = source.match(transport);
        const int first = at.captured(1).toInt(), last = at.captured(2).isEmpty() ? first : at.captured(2).toInt();
        Peer peer = Peer::of(from.captured(1).toStdString(), std::uint16_t(first));
        // An older rig leaves its address out, and then it is the one we are talking to.
        if (!peer.ip) peer = Peer::of(plainAddress(rtsps->peerAddress()), std::uint16_t(first));
        // Some rigs name no place for the pictures at all. Those send them on the bundle's socket.
        const int only = m_config.session.bundlePort;
        const bool nameless = !peer.valid() && only > 0;
        if (nameless) {
            shared = true;
            peer = Peer::of(plainAddress(rtsps->peerAddress()), std::uint16_t(only));
        }
        if (!peer.valid()) co_return refuse(u"SETUP named no address for the pictures"_s);
        if (const QByteArray fresh = a.headers.value("session").split(';').first().trimmed(); !fresh.isEmpty()) m_common.last().second = fresh;

        if (race) qCInfo(nvstLog).noquote() << "paths:" << race->told().constData() << (race->rig().ip != peer.ip ? "| the rig streams from another address" : race->rig().port != peer.port ? "| the rig streams from another port" : "| measured to where the rig streams from");
        m_way = race ? QString::fromLatin1(race->told().split('|').last().trimmed()) : u"not measured"_s;
        usualPort = peer.port;

        step = 4;
        NvstDeal deal;
        deal.peers = {peer};
        deal.shared = shared;
        deal.pointerChanged = rig.pointerChanged;
        // By public accounts NVIDIA's app opens the way to the first port only. The Apple TV app
        // does it to all.
        if (m_config.way == EngineConfig::AppleTv) for (int p = first + 1; p <= last && p < first + 16 && p <= 65535; ++p) deal.peers.push_back({peer.ip, std::uint16_t(p)});
        nvst::Announced ours;
        ours.key = rig.key;
        ours.keyId = rig.keyId;
        if (ours.key.empty()) {
            ours.key.resize(32);
            for (auto& b : ours.key) b = std::uint8_t(QRandomGenerator::system()->bounded(256));
            ours.keyId = QRandomGenerator::system()->generate();
        }
        deal.videoKey = ours.key;
        const Bytes salt = nvst::saltOf(ours.keyId);
        deal.videoKey.insert(deal.videoKey.end(), salt.begin(), salt.end());
        deal.videoTag = m_proof = rig.tag;
        deal.localUser = ours.user = randomText(4).toStdString();
        deal.localPassword = ours.password = randomText(22).toStdString();
        const std::string payload = a.headers.value("x-nv-ping-payload").toStdString();
        deal.videoUser = payload.empty() ? nvst::countDown(rig.user) : payload; // the rig counts the bundle one up from the pictures
        deal.bundleUser = payload.empty() ? rig.user : nvst::countUp(payload);
        deal.remotePassword = rig.password;
        deal.remoteFingerprint = rig.fingerprint;
        for (const auto& l : rig.surround) if (l.channels == m_config.audioChannels) deal.audio = l;
        if (const char* why = m_run->start(deal)) co_return refuse(QString::fromUtf8(why));
        m_link->attach(m_run.get());
        if (m_config.way == EngineConfig::AppleTv && !shared) m_run->video().punch();
        m_shape = u"%1, name %2 long, one below the other's %3, %4 ports from %5, %6 kbps, way %7%8"_s.arg(codecName(m_codec)).arg(payload.size())
                      .arg(payload.empty() ? u"unknown"_s : nvst::countUp(payload) == rig.user ? u"yes"_s : u"no"_s).arg(last - first + 1).arg(peer.port).arg(m_config.kbps).arg(m_config.way).arg(shared ? u", one socket"_s : u""_s);
        qCInfo(nvstLog).noquote() << "agreed:" << m_shape << "| the rig says:" << rig.facts.constData();

        ours.mode = m_config.mode;
        ours.codec = m_codec;
        ours.kbps = m_config.kbps;
        ours.audioChannels = m_config.audioChannels;
        ours.fingerprint = m_run->bundle().fingerprint();
        ours.localAddress = plainAddress(rtsps->localAddress());
        ours.bundlePort = m_run->bundle().port();
        ours.videoPort = peer.port;
        ours.chroma = m_config.way == EngineConfig::AppleTv ? 1 : 0;
        ours.shared = shared;
        ours.deep = m_config.deep && m_codec == Codec::Hevc && !ours.chroma;
        ours.strips = rig.strips;
        ours.finerHud = m_config.session.finerHud;
        ours.hdr = m_config.hdr && ours.deep;
        qCInfo(nvstLog) << "bits:" << (ours.deep ? 10 : 8) << (ours.hdr ? "in HDR" : "");
        qCInfo(nvstLog) << "finer signs and text:" << (ours.finerHud ? "on" : m_config.session.finerHud ? "left out" : "not offered");
        a = co_await rtsps->ask("ANNOUNCE", m_address, with({{"Content-Type", "application/sdp"}}), nvst::announcement(ours));
        if (gone()) co_return refuse(u"called off"_s);
        if (a.code != 200) co_return refuse(u"ANNOUNCE gave %1"_s.arg(a.code));

        step = 5;
        // The rig looks where to send the pictures when it is told to play, so the way has to be
        // open by then.
        if (!shared) m_run->video().punch();
        co_await QCoro::sleepFor(std::chrono::milliseconds(std::clamp(int(rtsps->rttMs()), 60, 250)));
        // NVIDIA's app has every channel open before PLAY. The rig sends its first pointer with the
        // first picture, so there has to be a way for it by then.
        QElapsedTimer waited;
        waited.start();
        while (!gone() && !m_run->bundle().ready() && waited.elapsed() < 2500) co_await QCoro::sleepFor(10ms);
        if (gone()) co_return refuse(u"called off"_s);
        qCInfo(nvstLog) << "before PLAY: control" << (m_run->bundle().ready() ? "open" : m_run->bundle().isOpen(Bundle::Control) ? "partly open" : "closed") << "after" << waited.elapsed() << "ms" << "| replies" << m_run->video().heard().replies.load() << "and" << m_run->bundle().replies() << "| round trip" << int(rtsps->rttMs()) << "ms on the control line, steps of the handshake on the stream's own socket" << m_run->bundle().steps().c_str() << "ms";
        if (shared && !m_otherWays.empty() && m_run->bundle().ready()) {
            m_trial = true;
            m_config.tryWays = false; // once is enough
            m_run->bundle().compare(std::exchange(m_otherWays, {}), race ? race->taken() : 0);
            while (!gone() && m_run->bundle().comparing() && waited.elapsed() < 4000) co_await QCoro::sleepFor(5ms);
            if (gone()) co_return refuse(u"called off"_s);
            qCInfo(nvstLog).noquote() << "ways:" << m_run->bundle().compared().c_str();
            m_way += u" | ways: "_s + QString::fromStdString(m_run->bundle().compared()); // so that one line has it all
            if (m_run->bundle().ways() == Bundle::Ways::Silent) co_return refuse(u"the rig fell silent when several ports asked"_s);
            m_moved = m_run->bundle().ways() == Bundle::Ways::Moved;
            checkWays();
        }
        if (rig.play) {
            a = co_await rtsps->ask("PLAY", m_address, m_common);
            if (gone()) co_return refuse(u"called off"_s);
            m_played = a.code;
            if (a.code != 200 && a.code != 455) co_return refuse(u"PLAY gave %1"_s.arg(a.code)); // 455: it is playing already
        }
        m_run->played();
        rtsps->keepAlive(m_address, m_common);
        m_answered = true;
        m_sincePicture.start();
        m_watch.start();
        emit rigAnswered();
        if (!gone()) emit progress(u"Starting the video"_s);
        co_return std::nullopt;
    } catch (const std::exception& e) {
        co_return refuse(QString::fromUtf8(e.what()));
    }
}

// ---- While it runs ----

bool NvstEngine::onTrial() const { return m_trial && (!m_live || (m_moved && m_lived.elapsed() < Settled)); }

// A rig that keeps to the first way need not be asked again for a while.
void NvstEngine::checkWays()
{
    if (m_trial && m_run->bundle().ways() == Bundle::Ways::Kept && !std::exchange(m_kept, true)) emit waysUseless();
}

void NvstEngine::watch()
{
    if (!m_run || m_over) return;
    m_run->setRtt(m_rtsps ? m_rtsps->rttMs() : -1);
    if (const qint64 n = m_run->pictures(); n != m_seen) {
        m_seen = n;
        checkWays();
        if (!m_live) m_lived.start();
        if (!std::exchange(m_live, true)) qCInfo(nvstLog).noquote() << "first picture:" << m_shape << (m_run->video().heard().shared ? "| on the bundle's socket" : "| on its own socket");
        m_sincePicture.restart();
        if (++m_watched == 5) {
            const auto room = m_run->bundle().room();
            const auto c = m_run->video().counters();
            qCInfo(nvstLog).noquote() << u"after 5 s: %1 packets, %2 lost, %3 repaired, %4 asked for again, %5 came | the bundle's socket holds %6 kB and has thrown away %7"_s
                .arg(c.packets).arg(c.lost).arg(c.repaired).arg(c.asked).arg(c.resent).arg(room.bytes / 1024).arg(room.dropped);
            // Beside each other, so that one start tells whether what was known before it foretold the rig's
            // own number.
            qCInfo(nvstLog).noquote() << u"the way: %1 | the rig answered the handshake in %2 ms | the round trip shown is %3 ms"_s.arg(m_way, QString::fromStdString(m_run->bundle().steps())).arg(m_run->rttMs(-1), 0, 'f', 0);
        }
        return;
    }
    const qint64 quiet = m_sincePicture.elapsed();
    // A rig that means to send does so at once. Waiting longer only puts off the way that works.
    if (!m_live && quiet >= (m_run->video().counters().packets ? 12000 : 4000)) {
        const auto& h = m_run->video().heard();
        const auto c = m_run->video().counters();
        fail(u"The rig started the stream, but no video arrived. Your network may be blocking it."_s,
             u"no picture: %1 media, %2 locked, %3 read, %4 replies, %5 asks, %6 other, %7 from elsewhere, proof %8, PLAY %9, control %10, "
              "%11 sent, %12 not sent, %13 sounds, %14 replies and %15 pictures' packets on the other socket, %16"_s
                 .arg(h.media.load()).arg(h.locked.load()).arg(c.packets).arg(h.replies.load()).arg(h.asks.load()).arg(h.other.load()).arg(h.strangers.load())
                 .arg(m_proof).arg(m_played).arg(m_run->bundle().isOpen(Bundle::Control) ? u"open"_s : u"closed"_s)
                 .arg(h.sent.load()).arg(h.unsent.load()).arg(m_run->bundle().sounds()).arg(m_run->bundle().replies()).arg(h.shared.load()).arg(m_shape));
    } else if (quiet >= (m_live && onTrial() ? 8000 : 20000)) {
        const bool control = m_run->bundle().isOpen(Bundle::Control);
        fail(control ? u"Video stopped arriving from the rig. Check your network and try again."_s : u"The rig\u2019s control channel didn\u2019t connect. Try again."_s, control ? u"no pictures"_s : u"no control channel"_s);
    } else if (quiet >= 1000 && (m_live || m_config.way == EngineConfig::AppleTv || m_run->video().counters().packets)) {
        m_run->askForKeyframe();
    }
}

void NvstEngine::setVolume(float volume)
{
    m_config.volume = volume;
    if (m_run) m_run->bundle().setVolume(volume);
}

void NvstEngine::requestKeyframe()
{
    if (m_run) m_run->askForKeyframe();
}

StreamStats NvstEngine::stats()
{
    StatsMeter::Totals t;
    if (m_run) {
        const auto c = m_run->video().counters();
        t = {c.packets, c.bytes, c.lost, c.pictures, c.jitter / 90, m_run->rttMs(m_rtsps ? m_rtsps->rttMs() : -1)};
    }
    auto s = m_meter.read(m_config, t, m_run ? &m_run->decoder() : nullptr);
    s.codec = codecName(m_codec);
    s.transport = u"Native"_s;
    if (m_run) s.framesWaited = m_run->video().counters().waited;
    const int heard = m_run ? m_run->bundle().audioChannels() : 0;
    s.audio = heard == 8 ? u"7.1"_s : heard == 6 ? u"5.1"_s : u"Stereo"_s;
    return s;
}

// ---- The end ----

void NvstEngine::takeDown()
{
    m_link->attach(nullptr);
    m_race.reset(); // its sockets are of no use to the next try
    if (!m_run) return;
    // It waits for the stream's threads, so it is not done on the interface's.
    m_down = QtConcurrent::run([run = m_run.release(), before = m_down]() mutable {
        if (before.isStarted()) before.waitForFinished();
        delete run;
    });
}

QFuture<void> NvstEngine::close()
{
    m_over = true;
    m_watch.stop();
    m_link->onCursor({});
    takeDown();
    QList<QFuture<void>> ends;
    if (m_down.isStarted()) ends << m_down;
    // The rig has to have let go of the session before it can be picked up again.
    if (m_rtsps && std::exchange(m_agreed, false) && !m_handedOver) ends << m_rtsps->ask("TEARDOWN", m_address, m_common, {}, 2000).then([](const QFuture<Rtsps::Answer>&) {});
    if (ends.isEmpty()) return QtFuture::makeReadyVoidFuture();
    return QtFuture::whenAll(ends.begin(), ends.end()).then([](const QList<QFuture<void>>&) {});
}

} // namespace kumori
