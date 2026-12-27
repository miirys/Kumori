#include "stream/nvst/NvstRun.h"

#include "stream/RemoteInput.h"
#include "stream/Reports.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>

#include <cmath>

namespace kumori {

using namespace std::chrono_literals;

Q_DECLARE_LOGGING_CATEGORY(nvstLog)

// The commands of the control channels.
enum Said : std::uint16_t { Network = 0x101, Outcome = 0x102, SessionTimer = 0x103, Ended = 0x109, Haptics = 0x10b, HdrMode = 0x10e, CursorSystem = 0x10f, CursorBitmap = 0x110, InputVersion = 0x20e, Surround = 0x408 };
enum Say : std::uint16_t {
    Ping = 0x200, PacingReport = 0x203, PictureAck = 0x204, Qos = 0x207, RtpStats = 0x208, RepeatStats = 0x20a, InputSwitch = 0x20b,
    WantKeyframe = 0x302, PointerInVideo = 0x308, PointerShapes = 0x30d, ChannelStats = 0x313, WantPackets = 0x317, Hello = 0x320, HelloToo = 0x321, CustomMessage = 0x10a,
};

static Bytes three(std::uint32_t a, std::uint32_t b, std::uint32_t c) { return Writer(12).le(a).le(b).le(c).take(); }

NvstRun::NvstRun(const EngineConfig& c, Codec codec, Events events)
    : m_early(c.way == EngineConfig::AppleTv), m_feed(c.feed), m_speakers(c.audioChannels), m_finerHud(c.session.finerHud), m_events(std::move(events)),
      m_video(codec),
      m_bundle(c.audioChannels, c.volume), m_decoder(std::make_unique<VideoDecoder>(codec, QSize(c.mode.width, c.mode.height), c.feed))
{
    m_decoder->onKeyframeNeeded = [this] { askForKeyframe(); };
    m_decoder->onDecoded = [this](const VideoDecoder::Stamp& stamp) { decoded(stamp); };
    auto& p = m_video.pictures();
    p.onPicture = [this](AccessUnit u) { m_decoder->submit(std::move(u)); };
    p.onMissing = [this](const std::vector<std::uint16_t>& missing) { askAgain(missing); };
    p.onKeyframeNeeded = [this] { askForKeyframe(); };
    m_bundle.onCommand = [this](std::uint16_t code, View payload) { heard(code, payload); };
    m_bundle.onOther = [this](std::span<std::uint8_t> packet) { return m_video.offer(packet); };
    m_bundle.onPicture = [this](View packet) { m_video.give(packet); };
    m_bundle.onWait = [this] { return m_video.attend(); };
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
    m_pointerChanged = deal.pointerChanged;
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
    case Network: {
        // Which stream it is about comes fourth. The three marks out of a hundred came with a later version.
        r.skip(4);
        const auto use = r.le<std::uint32_t>(), rtt = r.le<std::uint32_t>(), stream = r.le<std::uint32_t>();
        if (!r.ok() || stream || rtt > 5000) break;
        m_told.use = use;
        m_told.rtt = rtt;
        ++m_told.times;
        r.skip(4);
        const auto bandwidth = r.le<std::uint32_t>(), loss = r.le<std::uint32_t>(), delay = r.le<std::uint32_t>();
        if (!r.ok()) break;
        m_told.bandwidth = bandwidth;
        m_told.loss = loss;
        m_told.delay = delay;
        break;
    }
    case SessionTimer:
        if (const int s = secondsLeft(payload); s >= 0) m_events.timeLeft(s);
        break;
    case CustomMessage: {
        const auto from = std::ranges::find(payload, std::uint8_t('{'));
        QByteArray text(reinterpret_cast<const char*>(payload.data()) + (from - payload.begin()), qsizetype(payload.end() - from));
        while (text.endsWith('\0')) text.chop(1);
        if (const auto o = QJsonDocument::fromJson(text).object(); !o.isEmpty()) m_events.told(o);
        break;
    }
    case Ended: {
        const auto why = r.be<std::uint32_t>();
        m_events.ended(r.ok() ? why : 0);
        break;
    }
    case Haptics: m_events.rumble(payload); break;
    case CursorSystem: m_events.cursor(InputLink::CursorSource::SystemCommand, payload); break;
    case CursorBitmap: m_events.cursor(InputLink::CursorSource::BitmapCommand, payload); break;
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
    } else if (code == HdrMode && payload.size() >= 4) {
        // Nothing hangs on it: each picture says itself what it is.
        qCInfo(nvstLog) << "the rig's HDR mode:" << Reader(payload).le<std::uint32_t>();
    } else if (m_met.size() < 40 && m_met.insert(code).second) {
        qCInfo(nvstLog).noquote() << "the rig sends command" << QString::number(code, 16) << "| bytes" << payload.size();
    }
}

// The rig takes no input before it has had all of this, in this order.
void NvstRun::wakeInput()
{
    if (m_awake || !m_version || !m_greeted) return;
    m_awake = true;
    const auto say = [this](std::uint16_t code, View payload) { m_bundle.command(Bundle::Control, code, payload); };
    say(InputSwitch, three(0, 1, 0));
    // No pads yet. Each is announced when there is one.
    say(ri::PadEvent, ri::lone(ri::padRecord(0, 0, 0, 0, 0, 0, 0, 0, 0, 0), micros()));
    // No acceleration and Windows' middle speed, so that movement takes the rig's pointer as far as ours.
    say(ri::RemoteInput, ri::enveloped(25, Writer(8).be(std::uint32_t(0)).be(std::uint32_t(10)), micros()));
    // The rig keeps both settings for the next stream of the session. It draws its pointer until
    // InputCore has one to show. Only 2 makes it tell every change: with 1 it says "hidden" once.
    if (m_pointerChanged) say(PointerInVideo, Bytes{3});
    say(PointerShapes, Bytes{2});
    say(Hello, three(0, 19, 0));
    say(HelloToo, three(0, 0, 0));
    say(InputSwitch, three(0, m_pictures + 1, 1));
    say(ri::RemoteInput, ri::enveloped(13, Writer(2).le(std::uint16_t(1)), micros())); // rumble only comes when it is asked for
    // The announcement only allows for it. Zero is the strength it is meant to have.
    if (m_finerHud) m_bundle.command(Bundle::Custom, CustomMessage, Writer().text("{\"messageType\":\"SCXDeltaQpMap\",\"dataType\":\"application/json\",\"sizeInBytes\":8,\"messageRecipient\":\"NvStreamer\",\"data\":\"value:0;\"}"));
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

void NvstRun::decoded(const VideoDecoder::Stamp& stamp)
{
    ++m_pictures;
    if (stamp.came == Clock::time_point{}) return;
    const auto last = m_decoded.load();
    m_decoded = Run{stamp.frame, stamp.frame == last.newest + 1 ? last.count + 1 : 1};
    if (!m_bundle.isOpen(Bundle::LooseControl)) return;
    const auto f32 = [](double v) { return std::bit_cast<std::uint32_t>(float(v)); };
    const auto since = [](Clock::time_point from, Clock::time_point to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
    // Milliseconds after its first packet: when it went to the decoder and came out of it, and when
    // it is drawn, which is still to come and taken from the pictures before it.
    const double out = since(stamp.came, Clock::now()), in = since(stamp.came, stamp.started), drawn = out + m_feed->waitMs();
    Writer w(102);
    w.le(std::uint16_t(1)).le(std::uint16_t(9)).le(stamp.frame).zeros(4).le(std::bit_cast<std::uint64_t>(since(m_began, stamp.came)));
    for (const double v : {in, in, in, out, out, drawn}) w.le(f32(v));
    w.le(f32(-1)).zeros(24).le(stamp.bytes).zeros(18).le(f32(-1)).zeros(4);
    m_bundle.command(Bundle::LooseControl, PictureAck, w);
}

// The rig paces the game by these: which pictures came since the last report, how much slack they
// need, and how long one waits here once it is decoded. A long wait makes it slow the game down.
void NvstRun::reportPacing()
{
    const auto [newest, run] = m_decoded.load();
    const auto count = std::int32_t(newest - m_paced);
    if (!newest || count <= 0) return;
    const auto covered = std::min(run, std::uint32_t(m_paced ? std::min(count, 16) : 1));
    const double swayUs = m_video.counters().sway * 1000;
    Writer p(28);
    p.le(std::uint32_t(5)).zeros(4).le(covered).le(newest - covered + 1).le(std::uint32_t(8000 + std::clamp(swayUs, 8000.0, 40000.0)));
    p.le(std::uint32_t(std::clamp(m_feed->waitMs(), 0.0, 1000.0) * 1000)).zeros(4);
    m_bundle.command(Bundle::LooseControl, PacingReport, p);
    m_paced = newest;
}

void NvstRun::tick()
{
    const auto now = Clock::now();
    if (!m_played || !m_bundle.isOpen(Bundle::Control)) return;
    if (!m_greeted) greet();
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
    if (m_toldAt == Clock::time_point{}) m_toldAt = now;
    if (now - m_toldAt >= 15s) {
        m_toldAt = now;
        reports().start([r = m_video.rhythm(), c = m_video.counters(), mine = m_bundle.replies() ? m_bundle.rttMs() : -1, channels = m_bundle.channelRttMs(), line = m_line.load(), told = m_told.rtt.load(), times = m_told.times.exchange(0),
                         marks = std::array{m_told.bandwidth.load(), m_told.loss.load(), m_told.delay.load()}, use = m_told.use.load(), room = m_bundle.room(), away = m_bundle.away()] {
            qCInfo(nvstLog).noquote() << QStringLiteral("the rig's own beat: late %1, longest %2 ms | on the way %3, %4 ms longer than the shortest | sway %5 ms, repaired %6, lost %7").arg(r.rig.late).arg(r.rig.longestMs, 0, 'f', 1).arg(r.way.middle, 0, 'f', 1).arg(r.way.high, 0, 'f', 1).arg(c.sway, 0, 'f', 1).arg(c.repaired).arg(c.lost);
            // Whether what was repaired had been lost at all, and where in a picture it was missing.
            qCInfo(nvstLog).noquote() << QStringLiteral("packets %1, thrown away here %2, not understood %3 | repaired in %4 blocks, first third %5, middle %6, last %7, most in a row %8 | came anyway %9, %10 ms after").arg(c.packets).arg(room.dropped).arg(c.unread).arg(c.mended).arg(c.where[0]).arg(c.where[1]).arg(c.where[2]).arg(c.longestRun).arg(c.cameAnyway).arg(r.after.middle, 0, 'f', 2)
                                      << QStringLiteral("| out of order %1, asked for again %2, came %3 | a picture takes %4, %5 ms to come in").arg(c.disordered).arg(c.asked).arg(c.resent).arg(r.took.middle, 0, 'f', 1).arg(r.took.high, 0, 'f', 1);
            const auto& w = r.worst;
            qCInfo(nvstLog).noquote() << QStringLiteral("longest wait before the decoder %1 ms, %2 by the rig | its first packet %3 late, %4 to be whole, %5 behind others | of %6 packets and %7 for repair").arg(w.ms, 0, 'f', 1).arg(w.rig, 0, 'f', 1).arg(w.first, 0, 'f', 1).arg(w.whole, 0, 'f', 1).arg(w.behind, 0, 'f', 1).arg(w.packets).arg(w.repairs)
                                      << QStringLiteral("| %1 sent again, %2 in a row, asked after %3, there after %4 | %5 worked out, %6 out of order | pictures that needed one sent again %7, which took %8, %9 ms").arg(w.again).arg(w.run).arg(w.askedAfter, 0, 'f', 1).arg(w.answeredAfter, 0, 'f', 1).arg(w.made).arg(w.swapped).arg(c.waited).arg(r.again.middle, 0, 'f', 1).arg(r.again.high, 0, 'f', 1);
            qCInfo(nvstLog).noquote() << QStringLiteral("round trip %1 ms by the rig (told %2 times), %3 by the control channels, %4 by its answers to us, %5 by the control line | the rig's marks: bandwidth %6, loss %7, delay %8, %9 % in use").arg(told).arg(times).arg(channels, 0, 'f', 0).arg(mine, 0, 'f', 1).arg(line, 0, 'f', 1).arg(marks[0]).arg(marks[1]).arg(marks[2]).arg(use);
            // A packet that lay here for long was not the network's fault.
            qCInfo(nvstLog).noquote() << QStringLiteral("reading: a packet lay here for %1 ms at most | away from the socket for %2 ms at most, without a processor for %3 of them, %4 pages from the disk | %5 times over 4 ms").arg(away.lay, 0, 'f', 1).arg(away.ms, 0, 'f', 1).arg(away.crowded, 0, 'f', 1).arg(away.pages).arg(away.times);
        });
    }
    if (!m_bundle.isOpen(Bundle::LooseControl)) return;
    if (m_qosFrom == Clock::time_point{}) m_qosFrom = m_qosAt = now;
    if (now < m_qosAt) return;
    m_qosAt = std::max(m_qosAt + 55'556us, now - 50ms); // 18 a second
    reportPacing();
    const auto c = m_video.counters();
    const auto t = m_video.timing();
    const auto low = [](qint64 v) { return std::uint32_t(v); };
    const auto packets = c.packets - m_lastPackets, lost = std::max<qint64>(c.lost - m_lastLost, 0);
    const double ms = m_lastQos == Clock::time_point{} ? 0 : std::chrono::duration<double, std::milli>(now - m_lastQos).count();
    const double used = ms > 0 && t.kbps > 0 ? double(c.bytes - m_lastBytes) * 8 / ms / t.kbps * 100 : 0;
    Writer q(52);
    q.le(std::uint32_t(7)).zeros(4).le(m_qosCount++).le(t.frame).le(t.rigNow).le(std::uint32_t(std::clamp(t.behindUs, 0.0, 1e7)));
    q.le(std::uint16_t(std::min(c.jitter * 1e6 / 90000, 65535.0))).le(std::uint16_t(lost ? std::min<qint64>(lost * 10000 / (packets + lost), 10000) : 0));
    q.u8(std::uint8_t(std::clamp(used, 0.0, 100.0))).zeros(1).le(std::uint16_t(1000)).le(std::uint16_t(1000)).le(std::uint16_t(12708));
    q.le(t.ownNow).le(low(c.lost)).le(std::uint32_t(t.kbps)).le(t.rigTypical);
    m_bundle.command(Bundle::LooseControl, Qos, q);
    m_lastBytes = c.bytes;
    m_lastPackets = c.packets;
    m_lastLost = c.lost;
    m_lastQos = now;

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
}

} // namespace kumori
