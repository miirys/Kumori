// A game's page on its way out of a tile and back, and turned round halfway.

#include "ui/GameMotion.h"

#include <QTest>

using namespace kumori;

class MotionTest : public QObject {
    Q_OBJECT

    static constexpr double Frame = 1.0 / 60;
    static void run(GameMotion& m, int frames) { while (frames-- > 0) m.frame(Frame); }
    static double at(const GameMotion& m, int piece) { return m.links().at(piece).value<QObject*>()->property("q").toDouble(); }
    static void open(GameMotion& m, const QString& source) { m.open(source, QRectF(100, 100, 480, 270), {3}); }

private slots:
    void init() { Frames::reduced = false; }

    void arrivesAndGoesBack_data()
    {
        QTest::addColumn<QString>("source");
        QTest::newRow("tile") << QStringLiteral("library|a");
        QTest::newRow("banner") << QStringLiteral("hero|a");
    }
    void arrivesAndGoesBack()
    {
        QFETCH(QString, source);
        GameMotion m;
        open(m, source);
        run(m, 180);
        QVERIFY(m.covers());
        QCOMPARE(m.morph(), 1.0);
        QCOMPARE(m.trail(), 1.0);
        QCOMPARE(m.bud(), 1.0);
        for (int i = 0; i < GameMotion::PieceCount; ++i) QCOMPARE(at(m, i), 1.0);
        m.close();
        run(m, 60);
        QVERIFY(!m.artVisible());
        QCOMPARE(m.morph(), 0.0);
        QCOMPARE(m.trail(), 0.0);
        QCOMPARE(m.bud(), 0.0);
    }
    // The buttons used to wait until the row was nearly there. They open with the picture instead, one
    // after the other, go a little past their places and settle.
    void buttonsOpenWithThePicture()
    {
        GameMotion m;
        open(m, QStringLiteral("library|a"));
        run(m, 20);
        QVERIFY(m.morph() > 0.4 && m.morph() < 1);
        QVERIFY(m.morph() > m.bud() && m.bud() > m.trail());
        double most = 0;
        for (int i = 0; i < 25; ++i) { run(m, 1); most = std::max(most, m.trail()); }
        QVERIFY2(most > 1.02 && most < 1.15, qPrintable(QString::number(most)));
        run(m, 15);
        QVERIFY(std::abs(m.trail() - 1) < 0.02);
    }
    // The tile's words and the page's are never both there to be read.
    void namesDoNotMeet()
    {
        GameMotion m;
        open(m, QStringLiteral("library|a"));
        for (int i = 0; i < 60; ++i) { run(m, 1); QVERIFY(std::min(m.tileWords(), m.sinkWords()) < 0.01); }
        m.close();
        for (int i = 0; i < 40; ++i) { run(m, 1); QVERIFY(!m.artVisible() || std::min(m.tileWords(), m.sinkWords()) < 0.01); }
    }
    // The name is on its way from the first frame to the last, and only ever turns from one into the other.
    // It used to be gone for a few frames, there and back, which flashed.
    void nameIsNeverGone_data()
    {
        QTest::addColumn<int>("out");
        for (const int out : {4, 8, 14, 60}) QTest::addRow("%d", out) << out;
    }
    void nameIsNeverGone()
    {
        QFETCH(int, out);
        GameMotion m;
        open(m, QStringLiteral("library|a"));
        const auto goes = [&](int way, int frames) {
            double hand = way > 0 ? 0 : 1;
            for (int f = 0; f < frames && m.artVisible(); ++f) {
                run(m, 1);
                // The first frames only take the speed off that it had the other way.
                if (f > 5 || out == 60) {
                    QVERIFY2(way * (m.handover() - hand) > -0.02, qPrintable(QStringLiteral("frame %1").arg(f)));
                    QVERIFY(std::abs(m.handover() - hand) < 0.4);
                }
                hand = m.handover();
                for (const int piece : {int(GameMotion::Title), int(GameMotion::Genres)}) QCOMPARE(m.links().at(piece).value<QObject*>()->property("opacity").toDouble(), 1.0);
            }
        };
        goes(1, out);
        m.close();
        goes(-1, 60);
        QVERIFY(!m.artVisible() || m.handover() < 0.01);
    }
    // A logo turns into the written name while the picture goes fastest: whole on either side, and neither
    // the one nor the other for so few frames that nobody can see it.
    void logoMeltsOnTheWay()
    {
        GameMotion m;
        open(m, QStringLiteral("library|a"));
        const auto goes = [&](int way) {
            double at = m.melted();
            int soft = 0;
            for (int f = 0; f < 60 && m.artVisible(); ++f) {
                run(m, 1);
                QVERIFY(way * (m.melted() - at) >= 0);
                at = m.melted();
                soft += at > 0.37 && at < 0.93; // where Melt.qml has them out of focus
            }
            QCOMPARE(at, way > 0 ? 1.0 : 0.0);
            QVERIFY2(soft > 0 && soft <= 5, qPrintable(QString::number(soft)));
        };
        QCOMPARE(m.melted(), 0.0);
        goes(1);
        m.close();
        goes(-1);
        GameMotion page;
        open(page, QStringLiteral("hero|a"));
        QCOMPARE(page.melted(), page.sinks() ? 1.0 : 0.0);
    }
    // Turned round, a row that was behind used to run past the one above it.
    void turnsRoundInOrder_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<int>("out");
        QTest::addColumn<int>("home");
        for (const auto* s : {"library|a", "hero|a"})
            for (const int out : {4, 8, 14, 20, 30})
                for (const int home : {3, 8, 14}) QTest::addRow("%s %d %d", s, out, home) << QString::fromLatin1(s) << out << home;
    }
    void turnsRoundInOrder()
    {
        QFETCH(QString, source);
        QFETCH(int, out);
        QFETCH(int, home);
        GameMotion m;
        open(m, source);
        run(m, out);
        const auto rows = [&] { QList<double> q; for (int i = 0; i < GameMotion::PieceCount; ++i) q << at(m, i); return q; };
        const auto goes = [&](int way, int frames) {
            auto last = rows();
            // The first few frames only take the speed off that they had the other way.
            for (int f = 0; f < frames && m.artVisible(); ++f) {
                run(m, 1);
                const auto now = rows();
                if (f > 2 && m.artVisible()) for (int i = 0; i < now.size(); ++i) QVERIFY2((now[i] - last[i]) * way > -0.02, qPrintable(QStringLiteral("piece %1, frame %2: %3 to %4").arg(i).arg(f).arg(last[i]).arg(now[i])));
                last = now;
            }
        };
        m.close();
        goes(-1, home);
        if (!m.artVisible()) return;
        m.reopen();
        goes(1, 120);
        run(m, 120);
        QVERIFY(m.covers());
        QCOMPARE(m.morph(), 1.0);
        QCOMPARE(m.trail(), 1.0);
        QCOMPARE(m.bud(), 1.0);
    }
    void onlyFadesWithLessMotion()
    {
        Frames::reduced = true;
        GameMotion m;
        open(m, QStringLiteral("library|a"));
        QCOMPARE(m.grow(), 1.0);
        QCOMPARE(m.morph(), 1.0);
        QCOMPARE(m.trail(), 1.0);
        QCOMPARE(m.bud(), 1.0);
        QCOMPARE(m.tileWords(), 0.0);
        QCOMPARE(m.melted(), 1.0);
        run(m, 30);
        QVERIFY(m.covers());
    }
};

QTEST_GUILESS_MAIN(MotionTest)
#include "motion_test.moc"
