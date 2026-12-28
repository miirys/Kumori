// Feeds the browser route's receiver packets in awkward orders and reads the reports it sends.

#include "stream/media/Evenness.h"
#include "stream/webrtc/RtpVideo.h"
#include "stream/webrtc/Sdp.h"

#include <QTest>

#include <map>

using namespace kumori;
using namespace std::chrono_literals;

class RtpTest : public QObject {
    Q_OBJECT

    using Clock = RtpVideo::Clock;
    static constexpr int Extension = 3;

    // One packet of one picture, numbered both as video and for the arrival reports.
    static Bytes packet(int n)
    {
        Writer w;
        w.u8(0x90).u8(0x80 | 96).be(std::uint16_t(n)).be(std::uint32_t(n) * 1500).be(std::uint32_t(7));
        w.be(std::uint16_t(0xbede)).be(std::uint16_t(1)).u8(Extension << 4 | 1).be(std::uint16_t(n)).u8(0);
        w.u8(0x65).u8(0x88).u8(1);
        return w.take();
    }

    // What an arrival report says of each packet in it.
    static std::map<int, bool> read(const Bytes& b)
    {
        std::map<int, bool> out;
        Reader r(b);
        r.skip(12);
        const int base = r.be<std::uint16_t>(), count = r.be<std::uint16_t>();
        r.skip(4);
        for (int i = 0; i < count; i += 7) {
            const int chunk = r.be<std::uint16_t>();
            for (int k = 0; k < 7 && i + k < count; ++k) out[base + i + k] = (chunk >> (12 - 2 * k)) & 3;
        }
        return out;
    }

private slots:
    void newStreamForgetsTheWait()
    {
        PictureFeed feed;
        const auto at = Clock::now() - 10ms;
        bool more = false;
        feed.offer({}, {}, at);
        feed.take(more, at);
        feed.shown();
        QVERIFY(feed.waitMs() > 0);
        feed.reset();
        QCOMPARE(feed.waitMs(), 0.0);
    }

    // A new picture arrives while the two after a gap are being handed on.
    void recoveryKeepsOrder()
    {
        auto now = Clock::now();
        std::vector<int> seen;
        const auto numbered = [](int n) {
            auto b = packet(n);
            b.back() = std::uint8_t(n);
            return b;
        };
        RtpVideo video({.payload = 96}, [&](AccessUnit u) {
            seen.push_back(u.data.back());
            if (seen.back() == 3) video.packet(numbered(5), now);
        }, [](Bytes) {});
        video.packet(numbered(1), now);
        video.packet(numbered(3), now);
        video.packet(numbered(4), now);
        video.tick(now += 300ms, 20);
        QCOMPARE(seen, (std::vector<int>{1, 3, 4, 5}));
    }

    // One long pause and many short ones leave the same number of pictures, and must read apart.
    void unevenPicturesShow()
    {
        Evenness e;
        e.setFps(120);
        auto now = Evenness::Clock::time_point(1h);
        const auto pictures = [&](int n, std::chrono::microseconds step) { for (int i = 0; i < n; ++i) e.picture(now += step); };
        pictures(100, 8333us);
        QCOMPARE(e.take().late, 0);
        pictures(1, 280ms);
        pictures(100, 8333us);
        const auto pause = e.take();
        QCOMPARE(pause.late, 1);
        QCOMPARE(pause.longestMs, 280.0);
        for (int i = 0; i < 34; ++i) {
            pictures(1, 16667us);
            pictures(3, 8333us);
        }
        QCOMPARE(e.take().late, 34);
        e.reset();
        pictures(1, 5s);
        QCOMPARE(e.take().late, 0);
    }

    // The graph moves on by itself, keeps a pause in all of the time it took, and forgets.
    void tracesSteps()
    {
        Trace t;
        auto now = Trace::Clock::time_point(1h);
        const auto last = [&](int back) { return t.bars()[std::size_t(Trace::Bars - 1 - back)]; };
        for (int i = 0; i < 100; ++i) t.step(now += 10ms, 10);
        QCOMPARE(t.longest(), 10.0);
        QCOMPARE(last(6), 0.f);
        t.step(now += 600ms, 600);
        QCOMPARE(last(0), 600.f);
        QCOMPARE(last(2), 600.f);
        QCOMPARE(last(4), 10.f);
        t.advance(now += 1s);
        QCOMPARE(last(0), 0.f);
        QCOMPARE(t.longest(), 600.0);
        t.advance(now += 1min);
        QCOMPARE(t.longest(), 0.0);
    }

    // A packet that comes after the report on its neighbours must not make them read as lost.
    void lateArrivals()
    {
        std::vector<std::map<int, bool>> reports;
        RtpVideo video({.codec = Codec::H264, .payload = 96, .feedbackExtension = Extension}, [](AccessUnit) {},
                       [&](Bytes b) { if (b[1] == 205 && (b[0] & 31) == 15) reports.push_back(read(b)); });
        auto now = Clock::now();
        const auto come = [&](int n) { video.packet(packet(n), now += 1ms); };
        const auto report = [&] { video.tick(now += 60ms, 20); };

        for (int n = 100; n < 120; ++n) if (n != 105) come(n);
        report();
        QCOMPARE(reports.size(), 1u);
        for (const auto& [n, here] : reports[0]) QCOMPARE(here, n != 105);

        come(105);
        for (int n = 120; n < 130; ++n) come(n);
        report();
        QCOMPARE(reports.size(), 2u);
        QCOMPARE(reports[1].begin()->first, 105);
        QCOMPARE(reports[1].rbegin()->first, 129);
        for (const auto& [n, here] : reports[1]) QVERIFY2(here, qPrintable(QString::number(n)));

        // Nothing new, nothing to say. And one that is far too late is passed over.
        report();
        QCOMPARE(reports.size(), 2u);
        now += 700ms;
        report();
        come(101);
        report();
        QCOMPARE(reports.size(), 2u);
        come(130);
        report();
        QCOMPARE(reports.size(), 3u);
        QCOMPARE(reports[2].size(), 1u);
    }

    // The wait before asking again follows how long the rig really takes, whatever else is claimed.
    void asksAgainInTime()
    {
        int asked = 0;
        RtpVideo video({.codec = Codec::H264, .payload = 96, .resend = 97}, [](AccessUnit) {}, [&](Bytes b) { if (b[1] == 205 && (b[0] & 31) == 1) ++asked; });
        auto now = Clock::now();
        const auto again = [](int n) {
            Bytes b = packet(n);
            b[1] = 0x80 | 97;
            b.insert(b.begin() + 20, {std::uint8_t(n >> 8), std::uint8_t(n)});
            return b;
        };
        video.packet(packet(1), now);
        video.packet(packet(3), now += 1ms);
        video.tick(now += 4ms, 100);
        QCOMPARE(asked, 1);
        video.packet(again(2), now += 10ms);
        video.packet(packet(5), now += 1ms);
        video.tick(now += 4ms, 100);
        QCOMPARE(asked, 2);
        video.tick(now += 20ms, 100);
        QCOMPARE(asked, 3);
        QCOMPARE(video.counters().lost, 0);
    }

    // What the rig insists on goes over Kumori's own settings, and only for how pictures are coded.
    void rigInsists()
    {
        const QString ours = sdp::companion({2560, 1440, 120}, 100000, Codec::Av1, 300, QString());
        QCOMPARE(sdp::insisted(ours, QString()), ours);
        const auto lines = sdp::insisted(ours, QStringLiteral("video[0].adaptiveQuantization.spatialAQSetting:7\r\nvideo[0].enableAv1RcPrecisionFactor:0\r\n"
            "vqos[0].qpDelta.qpDeltaMinPercent:60\r\nvideo[0].parseRtcClientBlobs:1\r\nvideo[1].videoSplitEncodeStripsPerFrame:63\r\n")).split(QLatin1Char('\n'));
        const auto audio = lines.indexOf(QStringLiteral("m=audio 0 RTP/AVP"));
        for (const char* l : {"a=video.adaptiveQuantization.spatialAQSetting:7", "a=video.enableAv1RcPrecisionFactor:0", "a=vqos.qpDelta.qpDeltaMinPercent:60"}) {
            QCOMPARE(lines.count(QLatin1String(l)), 1);
            QVERIFY(lines.indexOf(QLatin1String(l)) < audio);
        }
        QCOMPARE(lines.size(), ours.split(QLatin1Char('\n')).size() + 2);
    }
};

QTEST_APPLESS_MAIN(RtpTest)
#include "rtp_test.moc"
