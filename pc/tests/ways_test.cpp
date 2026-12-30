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
        QVERIFY2(good >= 10, QByteArray::number(good));
    }
    // However often the same rig is gone to, the way there is as good as the first time.
    void overAndOver()
    {
        Internet::Plan plan;
        double more = 0; // than the shortest, all in all: a draw of ports can hold none of the best
        for (int i = 0; i < 30; ++i) {
            QByteArray told;
            more += lost(plan, 31, 300ms, &told);
            QVERIFY2(!told.contains("by chance"), told);
        }
        QVERIFY2(more < 30 * 3, QByteArray::number(more / 30)); // a port picked blindly loses 8.5
    }
    // The way there can change under a rig that was gone to before. The routers known from then are silent,
    // and one race later the new ones are known.
    void otherRouters()
    {
        Internet::Plan before, after;
        before.silent = {4, 5, 7, 9, 11, 12, 13}; // 6, 8 and 10 answer
        after.silent = {4, 6, 8, 10, 11, 12, 13}; // 5, 7 and 9
        QByteArray told;
        lost(before, 61, 300ms, &told);
        QVERIFY2(!told.contains("by chance"), told);
        lost(after, 61, 500ms, &told);
        lost(after, 61, 300ms, &told);
        QVERIFY2(!told.contains("by chance"), told);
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
