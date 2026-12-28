// A film for the queue, played from memory. It has to take as long as it is, and show all of it.

#include "stream/media/AdPlayer.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTest>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace {

class AdTest : public QObject {
    Q_OBJECT

    QByteArray film() const
    {
        QFile f(u":/ad.mp4"_s);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

private slots:
    void initTestCase() { qputenv("SDL_AUDIO_DRIVER", "dummy"); }
    void fromStartToEnd()
    {
        QElapsedTimer t;
        t.start();
        AdPlayer p(film(), 1);
        QSignalSpy pictures(&p, &AdPlayer::pictureChanged), done(&p, &AdPlayer::finished), failed(&p, &AdPlayer::failed);
        QVERIFY(done.wait(6000));
        QVERIFY2(t.elapsed() >= 2900 && t.elapsed() < 4000, QByteArray::number(t.elapsed()));
        QCOMPARE(pictures.size(), 75);
        QCOMPARE(p.picture().size(), QSize(320, 180));
        QVERIFY(p.seconds() > 2.9 && p.position() >= p.seconds());
        QVERIFY(failed.isEmpty());
    }
    void standsStill()
    {
        AdPlayer p(film(), 0);
        QSignalSpy started(&p, &AdPlayer::started), done(&p, &AdPlayer::finished);
        QVERIFY(started.wait(3000));
        p.setPaused(true);
        QTest::qWait(150);
        const double at = p.position();
        QTest::qWait(3500);
        QCOMPARE(p.position(), at);
        QVERIFY(done.isEmpty());
        p.setPaused(false);
        QVERIFY(done.wait(5000));
    }
    void notAFilm()
    {
        AdPlayer p("nothing that could be played", 1);
        QSignalSpy started(&p, &AdPlayer::started), failed(&p, &AdPlayer::failed);
        QVERIFY(failed.wait(3000));
        QVERIFY(started.isEmpty());
    }
    void cutShort()
    {
        AdPlayer p(film().first(20000), 0);
        QSignalSpy done(&p, &AdPlayer::finished), failed(&p, &AdPlayer::failed);
        QVERIFY(failed.wait(6000));
        QVERIFY(done.isEmpty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(AdTest)
#include "ad_test.moc"
