// Sends the native route's pictures over a network that loses, delays and swaps packets, on a clock
// of its own, and measures how evenly they come out. TABLE=1 prints every trace with its numbers.

#include "stream/nvst/Fec.h"
#include "stream/nvst/Pictures.h"

#include <QTest>

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <set>

using namespace kumori;
using namespace std::chrono_literals;

class LossTest : public QObject {
    Q_OBJECT

    using Clock = Pictures::Clock;
    using Ms = std::chrono::duration<double, std::milli>;

    // One way through the network. A picture is about 20 kB, 19 Mbps at 120 a second.
    struct Trace {
        const char* name;
        double fps = 120, kB = 20;
        double jitter = 1.2;                 // ms, how far the wait in the network's queue spreads
        double alone = 0;                    // chance that a packet is lost by itself
        double burst = 0, burstPackets = 0;  // chance that a run of them begins, and how long it gets
        double tail = 0;                     // chance that a picture loses its last two packets of data
        double swap = 0;                     // chance that a packet is held up for 1 to 3 ms and overtaken
        double awayFrom = 0, awayMs = 0;     // when the network is gone, and for how long
        double spikes = 0;                   // chance for each picture that everything waits 30 ms
        double againLost = 0;                // chance that a packet that was asked for is lost once more
        double stallEvery = 0, stallMs = 0;  // how often nobody reads what came, and for how long
    };
    struct Result {
        int sent = 0, came = 0, wrong = 0, hitches = 0, keys = 0;
        double stalled = 0, worst = 0, typical = 0, high = 0, back = 0; // ms
        qint64 resent = 0, needless = 0;
        Pictures::Counters counters;
    };

    static Bytes content(std::uint32_t index, bool key, std::size_t size)
    {
        // The rig's header with the length in it, then a sequence header or a frame.
        Bytes b(20);
        b[0] = 0x81;
        for (int i = 0; i < 4; ++i) b[std::size_t(16 + i)] = std::uint8_t((size - 20) >> (8 * i));
        if (key) b.insert(b.end(), {0x0a, 0x01, 0x00});
        b.push_back(0x30); // to the end of the picture
        std::minstd_rand fill(index);
        while (b.size() < size) b.push_back(std::uint8_t(fill()));
        return b;
    }

    static Result play(const Trace& t, double seconds, unsigned seed = 1, bool still = false)
    {
        constexpr double Way = 19.5; // ms
        constexpr int Room = 1200;
        std::mt19937 dice(seed);
        std::uniform_real_distribution<double> chance(0, 1);
        std::exponential_distribution<double> queue(1 / std::max(t.jitter, 0.01));
        std::lognormal_distribution<double> size(0, 0.5);

        const auto zero = Clock::time_point(1h);
        const auto at = [&](double ms) { return zero + std::chrono::duration_cast<Clock::duration>(Ms(ms)); };
        struct Packet {
            Bytes data;
            bool again;
        };
        std::multimap<double, Packet> way;            // what is on its way here, by when it arrives
        std::multimap<double, std::function<void()>> back; // and to the rig
        std::map<std::uint16_t, Bytes> history;
        std::map<std::uint32_t, std::pair<double, Bytes>> pictures; // when each one was sent, and what is in it
        std::set<std::uint16_t> here;
        Result out;
        double now = 0, last = 0, queueEnd = 0;
        int inBurst = 0;
        bool wantKey = false;
        std::vector<double> delays;
        double shown = -1;

        const auto put = [&](double when, const Bytes& data, bool again, bool drop) {
            if (t.awayMs > 0 && when >= t.awayFrom && when < t.awayFrom + t.awayMs) drop = true;
            if (inBurst > 0) {
                --inBurst;
                drop = true;
            } else if (t.burst > 0 && chance(dice) < t.burst) {
                inBurst = int(t.burstPackets * (0.5 + chance(dice)));
            }
            drop |= chance(dice) < (again && t.againLost > 0 ? t.againLost : t.alone);
            if (drop) return;
            double arrives = std::max(when + Way + queueEnd, last);
            if (t.swap > 0 && chance(dice) < t.swap) arrives += 1 + 2 * chance(dice);
            else last = arrives;
            way.emplace(arrives, Packet{data, again});
        };

        Pictures p(Codec::Av1);
        p.onPicture = [&](AccessUnit u) {
            const auto& [when, raw] = pictures.at(u.frame);
            ++out.came;
            if (!std::ranges::equal(u.data, View(raw).subspan(20))) ++out.wrong;
            delays.push_back(now - when - Way);
            if (shown >= 0) {
                const double step = now - shown, usual = 1000 / t.fps;
                if (step > 2.5 * usual) ++out.hitches, out.stalled += step - usual;
                out.worst = std::max(out.worst, step);
            }
            if (t.awayMs > 0 && !out.back && now > t.awayFrom + t.awayMs) out.back = now - t.awayFrom - t.awayMs;
            shown = now;
        };
        p.onMissing = [&](const std::vector<std::uint16_t>& missing) {
            back.emplace(now + Way, [&, missing] {
                for (const auto s : missing) if (const auto it = history.find(s); it != history.end()) {
                    ++out.resent;
                    if (here.contains(s)) ++out.needless;
                    put(now, it->second, true, false);
                }
            });
        };
        double keyAt = -1000;
        p.onKeyframeNeeded = [&] {
            if (now - keyAt < 250) return;
            keyAt = now;
            ++out.keys;
            back.emplace(now + Way, [&] { wantKey = true; });
        };

        std::uint16_t sequence = 65000;
        std::uint32_t place = 0xfffff0, index = 1;
        double pictureAt = 0, tickAt = 0, chased = -1;
        const auto chase = [&] {
            if (now - chased < 1) return;
            chased = now;
            p.tick(at(now), 39);
        };
        const double end = seconds * 1000;
        const auto awake = [&](double when) {
            const double into = t.stallEvery > 0 ? std::fmod(when, t.stallEvery) : t.stallMs;
            return into < t.stallMs ? when - into + t.stallMs : when;
        };
        while (now < end) {
            now = std::min({pictureAt, awake(tickAt), way.empty() ? end : awake(way.begin()->first), back.empty() ? end : back.begin()->first});
            while (!back.empty() && back.begin()->first <= now) {
                const auto work = std::move(back.begin()->second);
                back.erase(back.begin());
                if (!(t.awayMs > 0 && now >= t.awayFrom && now < t.awayFrom + t.awayMs)) work();
            }
            if (now >= pictureAt) {
                pictureAt += 1000 / t.fps;
                queueEnd = queue(dice) + (chance(dice) < t.spikes ? 30 : 0);
                const bool key = index == 1 || std::exchange(wantKey, false);
                const Bytes raw = content(index, key, still ? 600 : std::size_t(std::clamp(t.kB * 1000 * size(dice) * (key ? 4 : 1), 200.0, 400e3)));
                pictures[index] = {now, raw};
                ++out.sent;
                const int count = int((raw.size() + Room - 1) / Room), blocks = std::clamp((count + 99) / 100, 1, 4);
                const bool tail = chance(dice) < t.tail;
                double when = now;
                for (int b = 0, done = 0; b < blocks; ++b) {
                    const int sources = (count - done) / (blocks - b), repairs = (sources * 5 + 99) / 100;
                    std::vector<View> views;
                    for (int i = 0; i < sources; ++i) views.push_back(View(raw).subspan(std::size_t(done + i) * Room, std::min<std::size_t>(Room, raw.size() - std::size_t(done + i) * Room)));
                    for (int i = 0; i < sources + repairs; ++i, when += 1.0 / count) {
                        const bool repair = i >= sources;
                        const std::uint32_t flags = 1u | (done + i == count - 1 && !repair ? 2u : 0) | (b == 0 && i == 0 ? 4u : 0) | std::uint32_t(b) << 28 | std::uint32_t(blocks - 1) << 30;
                        Writer w(1300);
                        w.u8(0x90).u8(96).be(sequence).be(std::uint32_t(now * 90)).be(std::uint32_t(7)).be(std::uint16_t(0x4753)).be(std::uint16_t(4));
                        w.le(std::uint32_t(repair ? 0 : place++ << 8)).le(index).le(flags).le(std::uint32_t(5) << 4 | std::uint32_t(i) << 12 | std::uint32_t(sources) << 22);
                        if (repair) w.bytes(fec::parity(views, i - sources, repairs, Room));
                        else w.bytes(views[std::size_t(i)]);
                        Bytes data = w.take();
                        put(when, data, false, tail && b == blocks - 1 && !repair && i >= sources - std::min(2, repairs));
                        here.erase(std::uint16_t(sequence - 30000));
                        history[sequence++] = std::move(data);
                    }
                    done += sources;
                }
                ++index;
                pictures.erase(index - std::min(index, 3000u));
            }
            while (!way.empty() && awake(way.begin()->first) <= now) {
                const Packet packet = std::move(way.begin()->second);
                way.erase(way.begin());
                here.insert(std::uint16_t(packet.data[2] << 8 | packet.data[3]));
                p.packet(packet.data, at(now));
                chase();
            }
            if (now >= awake(tickAt)) {
                chase();
#ifdef OLD_WAITS
                tickAt = now + (p.waiting() ? 2 : 10); // the other socket's thread did this
#else
                tickAt = now + (p.waiting() ? 1 : 5);
#endif
            }
        }
        out.counters = p.counters();
        std::ranges::sort(delays);
        if (!delays.empty()) out.typical = delays[delays.size() / 2], out.high = delays[delays.size() * 99 / 100];
        return out;
    }

private slots:
    void table()
    {
        if (!qEnvironmentVariableIsSet("TABLE")) QSKIP("only for looking");
        const Trace traces[] = {
            {.name = "quiet"},
            {.name = "quiet, 60 a second", .fps = 60},
            {.name = "ends lost, as seen", .tail = 0.25},
            {.name = "0.3 % alone", .alone = 0.003},
            {.name = "1 % alone", .alone = 0.01},
            {.name = "3 % alone", .alone = 0.03},
            {.name = "3 % alone, 60", .fps = 60, .alone = 0.03},
            {.name = "runs of 8", .burst = 0.0004, .burstPackets = 8},
            {.name = "runs of 8, 60", .fps = 60, .burst = 0.0004, .burstPackets = 8},
            {.name = "runs of 30", .burst = 0.0002, .burstPackets = 30},
            {.name = "2 % swapped", .swap = 0.02},
            {.name = "wireless: spikes", .jitter = 4, .alone = 0.002, .spikes = 0.01},
            {.name = "ends in runs", .burst = 0.0004, .burstPackets = 8, .tail = 0.002},
            {.name = "sent again and lost", .alone = 0.006, .againLost = 0.6},
            {.name = "nobody reads for 17 ms", .stallEvery = 97.3, .stallMs = 17},
            {.name = "full rate, runs of 30", .kB = 100, .burst = 0.0001, .burstPackets = 30},
        };
        std::printf("%-24s %8s %6s %8s %8s %8s %8s %6s %7s %8s %6s %8s\n", "trace", "pictures", "came", "typical", "99 of 100", "hitches", "stalled", "worst", "keys", "resent", "needless", "repaired");
        for (const auto& t : traces) {
            Result sum;
            for (unsigned seed = 1; seed <= 3; ++seed) {
                const auto r = play(t, 60, seed);
                sum.sent += r.sent, sum.came += r.came, sum.wrong += r.wrong, sum.hitches += r.hitches, sum.keys += r.keys, sum.stalled += r.stalled;
                sum.worst = std::max(sum.worst, r.worst), sum.typical += r.typical / 3, sum.high += r.high / 3;
                sum.resent += r.resent, sum.needless += r.needless, sum.counters.repaired += r.counters.repaired;
            }
            std::printf("%-24s %8d %6d %8.2f %8.1f %8d %8.0f %6.0f %7d %8lld %6lld %8lld%s\n", t.name, sum.sent, sum.sent - sum.came, sum.typical, sum.high, sum.hitches, sum.stalled, sum.worst, sum.keys,
                        (long long)sum.resent, (long long)sum.needless, (long long)sum.counters.repaired, sum.wrong ? " WRONG" : "");
        }
        {
            const auto r = play({.name = "", .jitter = 0.5, .alone = 0.01}, 60, 1, true);
            std::printf("still scene, 1 %% alone: hitches %d, stalled %.0f, resent %lld\n", r.hitches, r.stalled, (long long)r.resent);
        }
        for (const auto [kB, away] : {std::pair{20.0, 50.0}, {20.0, 300.0}, {20.0, 3000.0}, {100.0, 4000.0}, {100.0, 6000.0}, {20.0, 18000.0}}) {
            const auto r = play({.name = "", .kB = kB, .awayFrom = 5000, .awayMs = away}, 40);
            std::printf("away for %.0f ms at %.0f kB: a picture %.0f ms after, %d never came\n", away, kB, r.back, r.sent - r.came);
        }
    }

    // Nothing may be asked for again, lost or held up while nothing goes wrong.
    void quietNetwork()
    {
        const auto r = play({.name = ""}, 20);
        QCOMPARE(r.wrong, 0);
        QCOMPARE(r.resent, 0);
        QCOMPARE(r.keys, 0);
        QVERIFY(r.sent - r.came <= 4); // on their way when it ends
    }

    // What the repair packets can mend costs no time and no request.
    void lostEnds()
    {
        const auto r = play({.name = "", .tail = 0.25}, 20);
        QCOMPARE(r.wrong, 0);
        QCOMPARE(r.hitches, 0);
        QVERIFY(r.counters.repaired > 500);
        QVERIFY(r.resent < 40);
    }

    void backAfterAnOutage()
    {
        for (const auto [kB, away] : {std::pair{20.0, 300.0}, {20.0, 3000.0}, {100.0, 6000.0}}) {
            const auto r = play({.name = "", .kB = kB, .awayFrom = 5000, .awayMs = away}, 15);
            QCOMPARE(r.wrong, 0);
            QVERIFY2(r.back > 0 && r.back < 350, qPrintable(QStringLiteral("%1 ms after %2").arg(r.back).arg(away)));
        }
    }

    // What lies unread was not lost, and is not asked for.
    void nobodyReads()
    {
        const auto r = play({.name = "", .stallEvery = 97.3, .stallMs = 17}, 20);
        QCOMPARE(r.wrong, 0);
        QCOMPARE(r.keys, 0);
        QVERIFY2(r.resent < 10, qPrintable(QString::number(r.resent)));
    }

    // The third request is waited for. Only when its packet is lost as well is the picture given up.
    void lostAgain()
    {
        const auto r = play({.name = "", .alone = 0.006, .againLost = 0.6}, 60);
        QCOMPARE(r.wrong, 0);
        QVERIFY2(r.sent - r.came < 35, qPrintable(QString::number(r.sent - r.came)));
    }

    void heavyLoss()
    {
        const auto r = play({.name = "", .alone = 0.03, .swap = 0.02}, 20);
        QCOMPARE(r.wrong, 0);
        QVERIFY(r.came > r.sent * 9 / 10);
    }
};

QTEST_APPLESS_MAIN(LossTest)
#include "loss_test.moc"
