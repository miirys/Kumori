#include "stream/nvst/NvstRun.h"

#include "stream/RemoteInput.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>

#include <cmath>

namespace kumori {

using namespace std::chrono_literals;

Q_DECLARE_LOGGING_CATEGORY(nvstLog)

// The commands of the control channels.
enum Said : std::uint16_t { Outcome = 0x102, SessionTimer = 0x103, Ended = 0x109, Haptics = 0x10b, CursorSystem = 0x10f, CursorBitmap = 0x110, InputVersion = 0x20e, Surround = 0x408 };
enum Say : std::uint16_t {
    Ping = 0x200, PacingReport = 0x203, PictureAck = 0x204, Qos = 0x207, RtpStats = 0x208, RepeatStats = 0x20a, InputSwitch = 0x20b,
    WantKeyframe = 0x302, PointerInVideo = 0x308, PointerShapes = 0x30d, ChannelStats = 0x313, WantPackets = 0x317, Hello = 0x320, HelloToo = 0x321,
};

static constexpr std::uint32_t Self = 0x4b554d4f; // what this side calls itself in its reports

static Bytes three(std::uint32_t a, std::uint32_t b, std::uint32_t c) { return Writer(12).le(a).le(b).le(c).take(); }

NvstRun::NvstRun(const EngineConfig& c, Codec codec, Events events)
    : m_early(c.way == EngineConfig::AppleTv), m_mode(c.mode), m_displayHz(c.displayHz), m_speakers(c.audioChannels), m_events(std::move(events)),
      m_pointer({.take = [this](PointerAsk::Way w) { askForPointer(w); },
                 .drawInVideo = [this](bool on) { m_bundle.command(Bundle::Control, PointerInVideo, Bytes{std::uint8_t(on)}); },
                 .note = [](const std::string& s) { qCInfo(nvstLog).noquote() << "pointer:" << QString::fromStdString(s); }}),
      m_video(codec),
      m_bundle(c.audioChannels, c.muted), m_decoder(std::make_unique<VideoDecoder>(codec, QSize(c.mode.width, c.mode.height), c.feed))
{
    m_decoder->onKeyframeNeeded = [this] { askForKeyframe(); };
    m_decoder->onDecoded = [this](const AccessUnit& u, double ms) { decoded(std::uint32_t(u.data.size()), ms); };
    auto& p = m_video.pictures();
    p.onPicture = [this](AccessUnit u) { m_decoder->submit(std::move(u)); };
    p.onMissing = [this](const std::vector<std::uint16_t>& missing) { askAgain(missing); };
    p.onKeyframeNeeded = [this] { askForKeyframe(); };
    m_bundle.onCommand = [this](std::uint16_t code, View payload) { heard(code, payload); };
    m_bundle.onOther = [this](std::span<std::uint8_t> packet) { return m_video.offer(packet); };
    m_bundle.onPicture = [this](View packet) { m_video.give(packet); };
    m_bundle.onPointer = [this](View message) { pointer(InputLink::CursorSource::Channel, message); };
    m_bundle.onTick = [this] { tick(); };
    m_bundle.onFailed = [this](const char* why) { m_events.failed(why); };
}

NvstRun::~NvstRun()
{
    // The video thread feeds the decoder, and both speak through the bundle, so they stop first.
    m_video.stop();
    m_decoder.reset();
}

const char* NvstRun::start(const NvstDeal& deal)
{
    if (const char* why = m_video.listen(deal)) return why;
    return m_bundle.start(deal);
}

// ---- What the rig says ----

// NVIDIA's app says hello after PLAY. The channel can be open sooner than that.
void NvstRun::greet()
{
    m_greeted = true;
    constexpr auto c = Bundle::Control;
    m_bundle.command(c, Hello, three(0, 19, 0));
    m_bundle.command(c, HelloToo, three(0, 0, 0));
    // A healthy stream starts with a whole picture by itself, and NVIDIA's app does not ask for one.
    if (m_early) m_bundle.command(c, WantKeyframe, Writer(2).le(std::uint16_t(0)));
    m_pingAt = m_talkAt = Clock::now();
    wakeInput();
}

static int secondsLeft(View json)
{
    const auto o = QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(json.data()), qsizetype(json.size()))).object();
    const auto look = [](const QJsonObject& in) {
        static const std::pair<const char*, double> units[] = {{"beforeEventMS", 0.001}, {"beforeEventMs", 0.001}, {"secondsLeft", 1}, {"seconds", 1}, {"minutes", 60}};
        for (const auto& [name, scale] : units) if (const auto v = in[QLatin1StringView(name)]; v.isDouble() && v.toDouble() >= 0) return int(v.toDouble() * scale);
        return -1;
    };
    if (const int s = look(o); s >= 0) return s;
    for (const auto& v : o) if (v.isObject()) if (const int s = look(v.toObject()); s >= 0) return s;
    return -1;
}

void NvstRun::heard(std::uint16_t code, View payload)
{
    noteCommand(code, payload);
    Reader r(payload);
    switch (code) {
    case SessionTimer:
        if (const int s = secondsLeft(payload); s >= 0) m_events.timeLeft(s);
        break;
    case Ended: {
        const auto why = r.be<std::uint32_t>();
        m_events.ended(r.ok() ? why : 0);
        break;
    }
    case Haptics: m_events.rumble(payload); break;
    case CursorSystem: pointer(InputLink::CursorSource::SystemCommand, payload); break;
    case CursorBitmap: pointer(InputLink::CursorSource::BitmapCommand, payload); break;
    case InputVersion:
        m_version = std::max<int>(r.le<std::uint16_t>(), 1);
        wakeInput();
        break;
    case Surround: {
        AudioLayout l;
        l.channels = int(r.le<std::uint32_t>());
        l.streams = int(r.le<std::uint32_t>());
        l.coupled = int(r.le<std::uint32_t>());
        r.skip(4);
        if (m_speakers <= 2 || (l.channels != 2 && l.channels != 6 && l.channels != 8) || l.streams + l.coupled != l.channels || l.coupled > l.streams || l.coupled < 0) break;
        bool good = true;
        for (int i = 0; i < l.channels; ++i) good &= (l.mapping[std::size_t(i)] = r.u8()) < l.channels;
        if (r.ok() && good) m_bundle.setLayout(inSpeakerOrder(l));
        break;
    }
    default: break;
    }
}

// Which commands the rig sends, for the log, and what it says of ours. Of the others only the size
// is written down, because some carry text about the session.
void NvstRun::noteCommand(std::uint16_t code, View payload)
{
    if (code == Outcome) {
        if (m_outcomes++ < 40) qCInfo(nvstLog).noquote() << "the rig on a command:" << QByteArray(reinterpret_cast<const char*>(payload.data()), qsizetype(std::min<std::size_t>(payload.size(), 8))).toHex(' ');
    } else if (m_met.size() < 40 && m_met.insert(code).second) {
        qCInfo(nvstLog).noquote() << "the rig sends command" << QString::number(code, 16) << "| bytes" << payload.size();
    }
}

void NvstRun::pointer(InputLink::CursorSource source, View message)
{
    m_events.cursor(source, message);
    m_pointer.told(source, message, Clock::now());
}

void NvstRun::askForPointer(PointerAsk::Way way)
{
    constexpr auto c = Bundle::Control;
    const Bytes on{1}, off{0};
    switch (way) {
    case PointerAsk::OffAndOn: m_bundle.command(c, PointerShapes, off); break;
    case PointerAsk::Window:
        m_bundle.command(c, PointerInVideo, on);
        m_bundle.command(c, Hello, three(0, 19, m_pictures));
        m_bundle.command(c, HelloToo, three(0, 0, m_pictures));
        break;
    case PointerAsk::Outside: m_bundle.command(c, PointerInVideo, off); break;
    case PointerAsk::Middle: {
        const auto w = std::uint16_t(m_mode.width), h = std::uint16_t(m_mode.height);
        m_bundle.command(c, ri::RemoteInput, ri::enveloped(5, Writer(10).be(std::uint16_t(w / 2)).be(std::uint16_t(h / 2)).be(std::uint16_t(0x0800)).be(w).be(h), micros()));
        break;
    }
    default: break;
    }
    m_bundle.command(c, PointerShapes, on);
}

// The rig takes no input before it has had all of this, in this order.
void NvstRun::wakeInput()
{
    if (m_awake || !m_version || !m_greeted) return;
    m_awake = true;
    const auto say = [this](std::uint16_t code, View payload) { m_bundle.command(Bundle::Control, code, payload); };
    const Bytes on{1};
    say(InputSwitch, three(0, 1, 0));
    // No pads yet. Each is announced when there is one.
    say(ri::PadEvent, ri::lone(ri::padRecord(0, 0, 0, 0, 0, 0, 0, 0, 0, 0), micros()));
    say(PointerInVideo, on);
    say(PointerShapes, on);
    say(Hello, three(0, 19, 0));
    say(HelloToo, three(0, 0, 0));
    say(InputSwitch, three(0, m_pictures + 1, 1));
    say(ri::RemoteInput, ri::enveloped(13, Writer(2).le(std::uint16_t(1)), micros())); // rumble only comes when it is asked for
    m_events.inputVersion(m_version);
}

// ---- What Kumori says ----

void NvstRun::askForKeyframe()
{
    {
        std::scoped_lock hold(m_keyLock);
        const auto now = Clock::now();
        if (now - m_keyAt < 250ms) return;
        m_keyAt = now;
    }
    m_bundle.command(Bundle::Control, WantKeyframe, Writer(2).le(std::uint16_t(0)));
    if (const std::uint32_t ssrc = m_ssrc) m_bundle.send(Bundle::Feedback, Writer(12).u8(0x81).u8(206).be(std::uint16_t(2)).be(Self).be(ssrc));
}

void NvstRun::askAgain(const std::vector<std::uint16_t>& missing)
{
    // Each entry is a first packet and a mask of the 64 after it.
    Writer entries;
    int count = 0;
    for (std::size_t i = 0; i < missing.size() && count < 255; ++count) {
        const std::uint16_t first = missing[i++];
        std::uint64_t mask = 0;
        for (; i < missing.size(); ++i) {
            const int ahead = std::uint16_t(missing[i] - first);
            if (ahead < 1 || ahead > 64) break;
            mask |= std::uint64_t(1) << (ahead - 1);
        }
        entries.le(first).le(mask);
    }
    if (count) m_bundle.command(Bundle::LooseControl, WantPackets, Writer(3 + entries.size()).le(std::uint16_t(2)).u8(std::uint8_t(count)).bytes(entries));
}

void NvstRun::decoded(std::uint32_t bytes, double ms)
{
    const auto now = Clock::now();
    const std::uint32_t number = ++m_pictures;
    const auto between = m_pictureAt == Clock::time_point{} ? 0u : std::uint32_t(std::min<std::int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now - m_pictureAt).count(), 10'000'000));
    m_pictureAt = now;
    if (!m_bundle.isOpen(Bundle::LooseControl)) return;
    const auto f32 = [](double v) { return std::bit_cast<std::uint32_t>(float(v)); };
    Writer w(102);
    w.le(std::uint16_t(1)).le(std::uint16_t(9)).le(number).zeros(4).le(std::bit_cast<std::uint64_t>(double(micros()) / 1000));
    for (int i = 0; i < 7; ++i) w.le(f32(ms));
    w.le(f32(-1)).zeros(16).zeros(4).le(bytes).zeros(8).le(std::uint32_t(16384)).zeros(8).le(between).zeros(2);
    m_bundle.command(Bundle::LooseControl, PictureAck, w);
    if (number % 7 == 1) {
        Writer p(28);
        p.le(std::uint32_t(5)).zeros(4).le(std::uint32_t(number == 1 ? 1 : 7)).le(number).le(std::uint32_t(1e6 / std::max(m_displayHz, 1.0)));
        p.le(between).le(std::uint32_t(1'000'000 / std::max(m_mode.fps, 1)));
        m_bundle.command(Bundle::LooseControl, PacingReport, p);
    }
}

void NvstRun::tick()
{
    const auto now = Clock::now();
    if (!m_played || !m_bundle.isOpen(Bundle::Control)) return;
    if (!m_greeted) greet();
    if (m_awake && m_pictures) {
        m_pointer.begin(now);
        m_pointer.tick(now);
    }
    if (now - m_pingAt >= 3s) {
        m_pingAt = now;
        m_bundle.command(Bundle::Control, Ping, Writer(4).le(std::uint32_t(m_pictures)));
    }
    if (now - m_talkAt >= 60s) {
        m_talkAt = now;
        const auto sent = m_bundle.sent();
        Bundle::Sent all;
        for (const auto& [code, s] : sent) {
            all.messages += s.messages;
            all.failed += s.failed;
            all.bytes += s.bytes;
        }
        Writer w;
        w.le(std::uint32_t(2)).le(micros()).le(all.messages).le(all.failed).le(all.bytes);
        for (const auto& [code, s] : sent) w.le(std::uint32_t(code)).le(s.messages).le(s.failed).le(s.bytes);
        m_bundle.command(Bundle::Control, ChannelStats, w);
    }
    if (!m_bundle.isOpen(Bundle::LooseControl)) return;
    if (m_qosFrom == Clock::time_point{}) m_qosFrom = m_qosAt = now;
    if (now < m_qosAt) return;
    m_qosAt = std::max(m_qosAt + 55'556us, now - 50ms); // 18 a second
    const auto c = m_video.counters();
    m_ssrc = c.ssrc;
    const auto low = [](qint64 v) { return std::uint32_t(v); };
    const auto jitter = low(qint64(c.jitter * 1e6 / 90000)), moved = low(std::abs(qint64(jitter) - qint64(m_lastJitter)));
    Writer q(52);
    q.le(std::uint32_t(7)).zeros(4).le(m_qosCount++).le(low(c.pictures)).le(low(c.bytes)).le(jitter).le(moved);
    q.le(std::uint16_t(now - m_qosFrom >= 1900ms ? 2 : 0)).le(std::uint16_t(1000)).le(std::uint16_t(1000)).le(std::uint16_t(12708));
    q.le(c.timestamp).zeros(4).le(low((c.bytes - m_lastBytes) * 8)).le(low(m_lastBytes));
    m_bundle.command(Bundle::LooseControl, Qos, q);
    m_lastJitter = jitter;
    m_lastBytes = c.bytes;

    if (const auto n = std::uint32_t(c.pictures); n - m_reported >= 120) {
        m_reported = n;
        Writer s(72);
        s.le(std::uint16_t(4)).le(std::uint16_t(0)).le(n).le(std::uint64_t(c.packets)).le(low(c.disordered)).le(low(c.gaps)).le(low(c.late)).le(low(c.late));
        s.le(low(c.repaired)).zeros(8).le(c.longestGap).le(c.deepest).zeros(16).le(low(c.twice));
        m_bundle.command(Bundle::LooseControl, RtpStats, s);
        Writer a(28);
        a.le(std::uint16_t(2)).le(std::uint16_t(0)).le(n).le(low(c.requests)).le(low(c.asked)).le(low(c.resent)).le(low(c.resent)).le(low(c.askedAgain));
        m_bundle.command(Bundle::LooseControl, RepeatStats, a);
    }

    if (c.ssrc && now - m_rtcpAt >= 1s && m_bundle.isOpen(Bundle::Feedback)) {
        // A receiver report (RFC 3550): how much was lost since the last one and in all.
        m_rtcpAt = now;
        const qint64 gone = std::max<qint64>(0, c.lost - m_reportLost), came = std::max<qint64>(0, c.packets - m_reportPackets);
        const auto share = std::uint32_t(gone + came ? std::min<qint64>(255, gone * 256 / (gone + came)) : 0);
        m_reportLost = c.lost;
        m_reportPackets = c.packets;
        Writer w(32);
        w.u8(0x81).u8(201).be(std::uint16_t(7)).be(Self).be(c.ssrc).be(share << 24 | std::uint32_t(std::min<qint64>(c.lost, 0x7fffff)));
        w.be(low(c.highest)).be(std::uint32_t(c.jitter)).zeros(8);
        m_bundle.send(Bundle::Feedback, w);
    }
}

} // namespace kumori
