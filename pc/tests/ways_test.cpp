// How the native route picks its way to a rig, over a pretend internet whose provider has several.

#include "internet.h"
#include "stream/nvst/PortRace.h"

#include <QElapsedTimer>
#include <QTest>

using namespace kumori;
using namespace std::chrono_literals;

class WaysTest : public QObject {
    Q_OBJECT

public:
    static inline bool Apart = false;

private:
    std::unique_ptr<Internet> m_net;
    static Peer rig(int number) { return Peer::of("198.51.100." + std::to_string(number), 5004); }
    // How much longer than the shortest the way of the socket is that was taken.
    double lost(const Internet::Plan& plan, int number, std::chrono::milliseconds time, QByteArray* told = nullptr)
    {
        m_net->change(plan);
        PortRace race;
        race.start(rig(number));
        std::this_thread::sleep_for(time);
        const auto socket = race.take();
        if (told) *told = race.told();
        return socket ? m_net->ms(socket->port(), rig(number)) - plan.rig : 1e9;
    }

private slots:
    void initTestCase()
    {
        const int door = Apart ? Internet::door(Internet::Here) : -1;
        if (door < 0) QSKIP("this system lets nobody have a network of their own");
        m_net = std::make_unique<Internet>(Internet::Plan(), door);
    }
    // Half of the ways are so much longer that nobody waits for their answers. Those come all the same,
    // while the next packet is under way, and must not count as very quick ones to that.
    void lateAnswers()
    {
        Internet::Plan plan;
        plan.forks = {{6, {0, 0, 6, 6, 6, 12}}, {9, {0, 9}}};
        int good = 0;
        for (int i = 0; i < 12; ++i) {
            plan.salt = std::uint32_t(100 + i);
            good += lost(plan, i + 1, 300ms) < 0.1;
        }
        QVERIFY2(good >= 11, QByteArray::number(good));
    }
    // As on one real line, where the far router has a shorter way back than the near one. Its first
    // answer is no reason to stop.
    void farRouterThatIsNearer()
    {
        Internet::Plan plan;
        plan.hops = {0.5, 3, 4, 6, 8, 10, 12, 30.5, 28, 27, 30, 31, 32};
        plan.forks = {{6, {0, 2, 4.5}}, {9, {0, 3}}};
        plan.atOnce = {};
        for (int i = 0; i < 4; ++i) {
            plan.salt = std::uint32_t(300 + i);
            QByteArray told;
            QVERIFY2(lost(plan, i + 21, 350ms, &told) < 0.1, told);
            int fast = 0, timed = 0; // near the best at hop 8, and of those at hop 10 as well
            for (const auto& one : told.split('|').first().split(':').last().simplified().split(' ')) {
                const auto both = one.split('/');
                if (both[0] != "-" && both[0].toDouble() < 31.8) ++fast, timed += both.size() > 1;
            }
            QVERIFY2(fast > 2 && timed == fast, told);
        }
    }
    void nobodyAnswers()
    {
        Internet::Plan plan;
        for (int hop = 1; hop <= 13; ++hop) plan.silent.insert(hop);
        QByteArray told;
        lost(plan, 41, 150ms, &told);
        QVERIFY2(told.contains("by chance"), told);
    }
    // A start in a hurry gets what there is, at once.
    void cutShort()
    {
        for (const auto time : {0ms, 5ms, 40ms, 90ms}) {
            PortRace race;
            race.start(rig(51));
            std::this_thread::sleep_for(time);
            QElapsedTimer clock;
            clock.start();
            QVERIFY(race.take());
            QVERIFY2(clock.elapsed() < 12, QByteArray::number(clock.elapsed()));
        }
    }
    void nothingReachesTheRig()
    {
        QVERIFY(m_net->sent() > 500);
        QCOMPARE(m_net->arrived(), 0);
    }
};

int main(int argc, char** argv)
{
    WaysTest::Apart = Internet::apart(); // before there are any threads
    QCoreApplication app(argc, argv);
    WaysTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "ways_test.moc"
