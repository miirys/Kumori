// The sound cushion against packets that come as unevenly as they do on a bad evening. The clock
// and the sound card are made up, so every run is the same.

#include "stream/media/SoundCushion.h"

#include <QTest>

#include <algorithm>
#include <functional>
#include <numeric>

using namespace kumori;

class AudioTest : public QObject {
    Q_OBJECT

    // Plays this many seconds of ten-millisecond packets. `late` says how long each is held up.
    // The card takes ten milliseconds at a time, as Windows does. Returns the gaps per second.
    static std::vector<int> play(SoundCushion& c, int seconds, const std::function<double(int)>& late, double& inHand)
    {
        std::vector<int> gaps(std::size_t(seconds) + 1);
        double queued = c.target(), card = 0, last = 0;
        for (int n = 0; n < seconds * 100; ++n) {
            const double now = std::max(last, n * 0.010 + late(n));
            for (; card <= now; card += 0.010) queued = std::max(0.0, queued - 0.010 * double(c.ratio()));
            const int before = c.gaps();
            if (c.before(queued, now - last) != SoundCushion::Do::Nothing) queued = c.target();
            gaps[std::size_t(now)] += c.gaps() - before;
            queued += 0.010;
            c.after(0.010);
            last = now;
        }
        inHand = queued;
        return gaps;
    }
    static int sum(const std::vector<int>& v, std::size_t from) { return std::accumulate(v.begin() + std::ptrdiff_t(from), v.end(), 0); }

private slots:
    void evenPackets()
    {
        SoundCushion c;
        double inHand = 0;
        QCOMPARE(sum(play(c, 120, [](int) { return 0.0; }, inHand), 0), 0);
        QVERIFY(inHand < 0.040);
    }
    // Every fifteenth is held up by thirty milliseconds.
    void unevenPackets()
    {
        SoundCushion c;
        double inHand = 0;
        const auto gaps = play(c, 60, [](int n) { return n % 15 == 14 ? 0.030 : 0.0; }, inHand);
        QVERIFY(sum(gaps, 0) <= 4);
        QCOMPARE(sum(gaps, 3), 0);
        QVERIFY(inHand < 0.090);
    }
    // One bad second, and then the time is given back.
    void recovers()
    {
        SoundCushion c;
        double inHand = 0;
        const auto gaps = play(c, 240, [](int n) { return n > 500 && n < 600 && n % 10 == 0 ? 0.050 : 0.0; }, inHand);
        QCOMPARE(sum(gaps, 7), 0);
        QVERIFY2(inHand < 0.050, qPrintable(QString::number(inHand)));
    }
    // A stall of a second leaves no lasting delay.
    void longStall()
    {
        SoundCushion c;
        double inHand = 0;
        play(c, 20, [](int n) { return n >= 500 && n < 600 ? (600 - n) * 0.010 : 0.0; }, inHand);
        QVERIFY2(inHand < 0.080, qPrintable(QString::number(inHand)));
    }
};

QTEST_APPLESS_MAIN(AudioTest)
#include "audio_test.moc"
