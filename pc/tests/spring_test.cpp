// Where a spring starts, and that one still moving when the app ends does no harm.

#include "ui/Spring.h"

#include <QTest>

using namespace kumori;

class SpringTest : public QObject {
    Q_OBJECT
private slots:
    void startsAtItsFirstValue()
    {
        Spring s;
        s.classBegin();
        s.setTo(5); // as a binding does while the page is being made
        s.componentComplete();
        QCOMPARE(s.value(), 5.0);
        QVERIFY(!s.moving());
    }
    // Every page's scroll is one of these. The first turn of the wheel used to jump.
    void travelsToAValueThatComesLater()
    {
        Spring s;
        s.classBegin();
        s.componentComplete();
        s.setTo(190);
        QVERIFY(s.moving());
        QVERIFY(s.value() < 100);
        QTRY_COMPARE(s.value(), 190.0);
    }
    // The highlight of a list, sent on to another row while it still moves.
    void keepsItsSpeedWhenShifted()
    {
        Spring s;
        s.componentComplete();
        s.setTo(100);
        QTRY_VERIFY(s.value() > 20);
        const double at = s.value(), speed = s.speed();
        s.shift(-50);
        QCOMPARE(s.value(), at - 50);
        QCOMPARE(s.speed(), speed);
        QTRY_COMPARE(s.value(), 100.0);
    }
    void isLeftMoving()
    {
        auto* s = new Spring; // never deleted, so it still moves when main returns
        s->componentComplete();
        s->setProperty("response", 100);
        s->setTo(1000);
        QTest::qWait(50);
        QVERIFY(s->moving());
    }
};

QTEST_GUILESS_MAIN(SpringTest)
#include "spring_test.moc"
