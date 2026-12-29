// Whether every picture on show is as fine as it is drawn, on every step of a fling, of a jump along a
// long library, of a quick change of tabs and of a game's page. The whole interface runs on a library of
// hundreds, with pictures of the sizes the service has, from a server of its own that is as slow and as
// far away as asked for: FAR=40 (ms) WIDE=50 (Mbit/s), WINDOW=2560x1440. TELL=1 writes down what each step was short of.
#include <QtCore>
#include <QtGui>
#include <QtNetwork>
#include <QtQml>
#include <QtQuick>
#include <QtTest>

#define private public // the library is put there by hand
#include "app/AppModel.h"
#undef private
#include "ui/GameMotion.h"
#include "ui/Images.h"
#include "ui/Shell.h"

using namespace Qt::StringLiterals;
using namespace kumori;

namespace {

QQuickWindow* window = nullptr;
Shell* shell = nullptr;
int number(const char* name, int otherwise) { bool ok = false; const int n = qEnvironmentVariableIntValue(name, &ok); return ok ? n : otherwise; }

// A picture with as much in it as a photograph, so that it is as heavy to fetch and to read as one.
QByteArray picture(int seed, int wide)
{
    static QHash<std::pair<int, int>, QByteArray> made;
    auto& out = made[{seed, wide}];
    if (!out.isEmpty()) return out;
    const QDir kept(QDir::tempPath() + u"/kumori-crisp"_s);
    kept.mkpath(u"."_s);
    QFile file(kept.filePath(u"%1-%2.webp"_s.arg(seed).arg(wide)));
    if (file.open(QIODevice::ReadOnly)) return out = file.readAll();
    QImage i(1920, 1080, QImage::Format_RGB32);
    i.fill(QColor::fromHsv(seed * 47 % 360, 150, 90));
    QRandomGenerator random{quint32(seed + 1)};
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    for (int n = 0; n < 9000; ++n) {
        const double r = 2 + 90 * std::pow(random.generateDouble(), 6);
        p.setBrush(QColor::fromHsv((seed * 47 + random.bounded(90)) % 360, 60 + random.bounded(160), 40 + random.bounded(210), 150));
        p.drawEllipse(QPointF(random.bounded(1920), random.bounded(1080)), r, r * (0.4 + random.generateDouble()));
    }
    p.end();
    QBuffer to(&out);
    to.open(QIODevice::WriteOnly);
    i.scaledToWidth(wide, Qt::SmoothTransformation).save(&to, "WEBP", 82);
    if (file.open(QIODevice::WriteOnly)) file.write(out);
    return out;
}

// Hands them out over one line that all of them share.
class Server : public QTcpServer {
public:
    std::atomic<int> asked = 0, sent = 0;
    std::atomic<qint64> bytes = 0;
    int far = number("FAR", 40), wide = number("WIDE", 50);

private:
    QElapsedTimer m_clock;
    double m_free = 0;
    void incomingConnection(qintptr handle) override
    {
        if (!m_clock.isValid()) m_clock.start();
        auto* s = new QTcpSocket(this);
        s->setSocketDescriptor(handle);
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, this, [this, s] {
            while (s->canReadLine()) {
                const QByteArray line = s->readLine().trimmed();
                if (line.startsWith("GET ")) s->setProperty("path", line.split(' ').value(1));
                if (line.isEmpty()) answer(s, QUrl::fromPercentEncoding(s->property("path").toByteArray()));
            }
        });
    }
    void answer(QTcpSocket* s, const QString& path)
    {
        ++asked;
        static const QRegularExpression parts(u"/apps/(\\d+)/.*w=(\\d+)"_s);
        const auto m = parts.match(path);
        const QByteArray body = m.hasMatch() ? picture(m.captured(1).toInt() % 6, m.captured(2).toInt()) : QByteArray();
        const double now = double(m_clock.nsecsElapsed()) / 1e6;
        m_free = std::max(m_free, now + far) + double(body.size()) * 8 / (wide * 1000.0);
        QTimer::singleShot(int(m_free - now), Qt::PreciseTimer, s, [this, s, body] {
            ++sent;
            bytes += body.size();
            s->write((body.isEmpty() ? "HTTP/1.1 404 No\r\n" : "HTTP/1.1 200 OK\r\nContent-Type: image/webp\r\nCache-Control: max-age=31536000\r\n") + QByteArray("Content-Length: ") + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        });
    }
};

template <typename Fits> void gather(QQuickItem* in, const Fits& fits, QList<QQuickItem*>& out)
{
    if (!in->isVisible()) return;
    if (fits(in)) out.append(in);
    for (QQuickItem* c : in->childItems()) gather(c, fits, out);
}
template <typename Fits> QList<QQuickItem*> all(const Fits& fits)
{
    QList<QQuickItem*> found;
    gather(window->contentItem(), fits, found);
    return found;
}
QQuickItem* named(const QString& name)
{
    const auto found = all([&](QQuickItem* i) { return i->property("landing").isValid() && i->isEnabled() && i->property("label") == name; });
    return found.isEmpty() ? nullptr : found.last();
}
QQuickItem* page()
{
    const auto found = all([](QQuickItem* i) { return i->property("haste").isValid() && i->property("shelfAt").isValid() && i->property("current").toBool(); });
    return found.isEmpty() ? nullptr : found.first();
}
double seenOf(QQuickItem* i)
{
    double o = 1;
    for (; i; i = i->parentItem()) o *= i->opacity();
    return o;
}
QList<QQuickItem*> cards() { return all([](QQuickItem* i) { return i->property("posterWidth").isValid() && i->property("veil").isValid(); }); }

struct Tally {
    int steps = 0, shown = 0, bare = 0, coarse = 0, soft = 0, wait = 0, worst = 0;
    double least = 9;
    QHash<QString, int> since;
    QString text() const
    {
        return u"%1 steps, %2 pictures: %3 not there, %4 too small, %5 out of focus; longest without %6 ms; least %7 dots to a dot"_s
            .arg(steps).arg(shown).arg(bare).arg(coarse).arg(soft).arg(worst).arg(least, 0, 'f', 2);
    }
};

} // namespace

class CrispTest : public QObject {
    Q_OBJECT

    Server* m_server = nullptr;
    QThread m_line;
    Tally m_tally;
    QTimer m_look;
    QElapsedTimer m_clock;

    void look()
    {
        ++m_tally.steps;
        const double scale = window->effectiveDevicePixelRatio();
        const QRectF frame(0, 0, window->width(), window->height());
        const int now = int(m_clock.elapsed());
        QHash<QString, int> since;
        for (QQuickItem* c : cards()) {
            const QRectF at = c->mapRectToScene(c->boundingRect());
            if (at.intersected(frame).height() < 0.1 * at.height() || at.intersected(frame).width() < 0.1 * at.width() || seenOf(c) < 0.05) continue;
            QQuickItem *art = nullptr, *drawn = nullptr;
            for (QQuickItem* i : c->childItems()) {
                if (i->inherits("QQuickImage") && i->property("shown").isValid()) art = i;
                if (i->property("haze").isValid() || i->property("aspect").isValid()) drawn = i;
            }
            if (!art || !drawn) continue;
            ++m_tally.shown;
            const QString who = c->property("source").toString();
            const bool there = art->implicitWidth() > 0 && art->property("shown").toDouble() > 0.99;
            if (there) {
                const double aspect = art->implicitWidth() / art->implicitHeight(), frameAspect = at.width() / at.height();
                const double dots = (aspect > frameAspect ? art->implicitHeight() / at.height() : art->implicitWidth() / at.width()) / scale;
                m_tally.least = std::min(m_tally.least, dots);
                if (dots < 0.99) ++m_tally.coarse;
                if (drawn->property("soft").toDouble() > 0.01) ++m_tally.soft;
            } else {
                ++m_tally.bare;
                since[who] = m_tally.since.value(who, now);
                m_tally.worst = std::max(m_tally.worst, now - since[who]);
                if (qEnvironmentVariableIsSet("TELL")) qInfo("%d ms: %s, art %d", now, qPrintable(who), art->property("status").toInt());
            }
        }
        m_tally.since = since;
        // The picture of a game's page, on its way or there.
        for (QQuickItem* s : all([](QQuickItem* i) { return i->property("vague").isValid() && i->property("motion").isValid(); })) {
            const auto* m = s->property("motion").value<GameMotion*>();
            if (!m || !m->artVisible() || m->cover() < 0.05 || s->property("shown").toDouble() < 0.05) continue;
            ++m_tally.shown;
            const double wide = s->property("at").toRectF().width() * s->mapRectToScene(QRectF(0, 0, 1, 1)).width() * scale;
            const double has = s->property("sharp").toDouble() >= 0.99 ? s->property("fine").toDouble() : s->property("coarse").toDouble();
            const double dots = has / std::max(1.0, wide);
            m_tally.least = std::min(m_tally.least, dots);
            if (has <= 0) ++m_tally.bare;
            else if (dots < 0.99) { ++m_tally.coarse; m_tally.wait = now; }
            if (qEnvironmentVariableIsSet("TELL")) qInfo("page: %.0f dots for %.0f, %.2f grown", has, wide, m->grow());
        }
    }
    void begin() { m_tally = {}; m_clock.start(); m_look.start(8); }
    QString end(const char* what)
    {
        m_look.stop();
        const QString t = u"%1: %2"_s.arg(QString::fromLatin1(what), m_tally.text());
        qInfo("%s | asked %d, %.1f MB so far", qPrintable(t), m_server->asked.load(), double(m_server->bytes) / 1e6);
        return t;
    }
    void wheel(int notches, int apart)
    {
        const QPointF at(window->width() / 2.0, window->height() / 2.0);
        for (int i = 0; i < std::abs(notches); ++i) {
            QTest::wheelEvent(window, at, QPoint(0, notches > 0 ? -120 : 120));
            QTest::qWait(apart);
        }
    }
    void press(QQuickItem* i, int before = 0)
    {
        const QPoint at = i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
        QTest::mouseMove(window, at + QPoint(3, 2));
        QTest::mouseMove(window, at);
        QTest::qWait(before);
        QTest::mousePress(window, Qt::LeftButton, {}, at);
        QTest::qWait(35);
        QTest::mouseRelease(window, Qt::LeftButton, {}, at);
    }
    void away() { QTest::mouseMove(window, QPoint(window->width() / 2, 4)); }
    QQuickItem* tile(int n)
    {
        QList<QQuickItem*> in;
        for (QQuickItem* c : cards()) {
            const QRectF at = c->mapRectToScene(c->boundingRect());
            if (QRectF(0, 90, window->width(), window->height() - 100).contains(at)) in.append(c);
        }
        return in.value(n % std::max<qsizetype>(1, in.size()));
    }
    void held()
    {
        double dots = 0;
        int pictures = 0;
        QSet<QObject*> seen;
        QSet<std::pair<QString, int>> kept; // two that show the same one share it
        std::function<void(QObject*)> add = [&](QObject* o) {
            if (seen.contains(o)) return;
            seen.insert(o);
            for (QObject* c : o->children()) add(c);
            if (auto* i = qobject_cast<QQuickItem*>(o)) for (QQuickItem* c : i->childItems()) add(c);
            if (o->inherits("QQuickImage") && o->property("source").toString().startsWith(u"image://tile/") && !kept.contains({o->property("source").toString(), o->property("implicitWidth").toInt()})) kept.insert({o->property("source").toString(), o->property("implicitWidth").toInt()}), dots += o->property("implicitWidth").toDouble() * o->property("implicitHeight").toDouble(), ++pictures;
        };
        add(window->contentItem());
        QFile status(u"/proc/self/status"_s);
        const auto lines = status.open(QIODevice::ReadOnly) ? QString::fromLatin1(status.readAll()) : QString();
        static const QRegularExpression most(u"VmHWM:\\s+(\\d+)"_s);
        qint64 disk = 0;
        for (QDirIterator f(QStandardPaths::writableLocation(QStandardPaths::CacheLocation), QDir::Files, QDirIterator::Subdirectories); f.hasNext();) disk += f.nextFileInfo().size();
        qInfo("%d tiles in memory, %.0f MB with their smaller copies; %.0f MB on disk; at most %d MB for the whole test", pictures, dots * 4 * 4 / 3 / 1e6, double(disk) / 1e6, most.match(lines).captured(1).toInt() / 1000);
    }

    // None too small or out of focus, and hardly one not there yet.
    void sharp()
    {
        QVERIFY(m_tally.shown > 0);
        QCOMPARE(m_tally.coarse + m_tally.soft, 0);
        if (m_server->far <= 40 && m_server->wide >= 50) QVERIFY(m_tally.bare <= m_tally.shown / 50);
    }

private slots:
    void initTestCase()
    {
        for (int i = 0; i < 6; ++i) for (int w : {320, 1280, 1920, 2560, 3840}) picture(i, w);
        m_server = new Server;
        m_server->moveToThread(&m_line);
        connect(&m_line, &QThread::finished, m_server, &QObject::deleteLater);
        m_line.start();
        QMetaObject::invokeMethod(m_server, [this] { m_server->listen(QHostAddress::LocalHost); }, Qt::BlockingQueuedConnection);
        const QString root = u"http://127.0.0.1:%1/img.nvidiagrid.net/apps/"_s.arg(m_server->serverPort());
        m_look.setTimerType(Qt::PreciseTimer);
        connect(&m_look, &QTimer::timeout, this, &CrispTest::look);

        shell = Shell::instance();
        shell->setStartPage(u"library"_s);
        const QString size = qEnvironmentVariable("WINDOW", u"2560x1440"_s);
        shell->setWindowed(size);
        shell->setDemo();
        auto* model = shell->model();
        model->useFixtures(u"many"_s);
        int n = 0;
        const auto real = [&](Game& g) {
            if (g.hero.isEmpty()) return;
            const QString id = root + QString::number(g.hero.section(u'/', -1).toInt());
            g.hero = Game::sized(id + u"/HERO.jpg"_s, 3840);
            g.banner = Game::sized(id + u"/TV.jpg"_s, 1280);
            g.boxArt = {};
            g.logo = {};
            g.screenshots = {Game::sized(root + QString::number(++n) + u"/S.jpg"_s, 1280)};
        };
        auto games = model->m_library;
        for (auto& g : games) real(g);
        model->setLibrary(games);
        for (auto& s : model->m_shelves) for (auto& g : s.games) real(g);
        model->arrange();
        auto* engine = new QQmlApplicationEngine(this);
        installImages(engine);
        connect(engine, &QQmlApplicationEngine::objectCreated, this, [](QObject* made) {
            window = qobject_cast<QQuickWindow*>(made);
            if (window) shell->attach(window);
        });
        engine->loadFromModule("Kumori", "Main");
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        QCOMPARE(window->width(), size.section(u'x', 0, 0).toInt());
        window->requestActivate();
        begin();
        QTest::qWait(number("SETTLE", 4000));
        end("start");
        held();
        QVERIFY(page());
    }
    void fling()
    {
        begin();
        wheel(30, 30);
        QTest::qWait(900);
        end("fling down");
        held();
        sharp();
        begin();
        wheel(-20, 30);
        QTest::qWait(900);
        end("and back up");
        sharp();
        begin();
        for (int i = 0; i < 6; ++i) wheel(i % 2 ? -5 : 5, 25);
        QTest::qWait(900);
        end("turned round");
        sharp();
    }
    void jump()
    {
        begin();
        for (double part : {0.9, 0.2, 0.7, 0.0}) {
            if (qEnvironmentVariableIsSet("TELL")) qInfo("%lld ms: to %.1f", m_clock.elapsed(), part);
            QMetaObject::invokeMethod(page(), "scrollTo", Q_ARG(QVariant, part * page()->property("most").toDouble()), Q_ARG(QVariant, 0.2));
            QTest::qWait(700);
        }
        end("dragged by the bar");
        QCOMPARE(m_tally.coarse + m_tally.soft, 0);
        QVERIFY2(m_tally.worst < 700, "a tile stayed empty for too long");
    }
    void tabs()
    {
        begin();
        for (const auto& t : {u"Home"_s, u"Library"_s, u"Search"_s, u"Library"_s, u"Home"_s, u"Library"_s}) {
            press(named(t));
            QTest::qWait(260);
        }
        QTest::qWait(900);
        end("tabs");
        sharp();
    }
    void open_data()
    {
        QTest::addColumn<int>("before");
        for (int ms : {900, 350, 120, 30}) QTest::addRow("%d ms on the tile", ms) << ms;
    }
    void open()
    {
        QFETCH(int, before);
        QMetaObject::invokeMethod(page(), "scrollTo", Q_ARG(QVariant, (0.1 + 0.2 * QTest::currentTestFailed() + before / 2000.0) * page()->property("most").toDouble()), Q_ARG(QVariant, 0.2));
        away();
        QTest::qWait(1500);
        QQuickItem* t = tile(3 + before % 7);
        QVERIFY(t);
        begin();
        press(t, before);
        QTest::qWait(1300);
        end((QByteArray(QTest::currentDataTag()) + ", in").constData());
        if (m_tally.coarse) qInfo("too small until %d ms after", m_tally.wait - before);
        QVERIFY(m_tally.wait - before < 700);
        begin();
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(900);
        end("and out");
        QVERIFY(m_tally.least > 0.9);
        away();
    }
    void cleanupTestCase()
    {
        m_line.quit();
        m_line.wait();
    }
};

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_OFFSCREEN_NO_GLX", "1");
    QTemporaryDir home;
    for (const char* name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "APPDATA", "LOCALAPPDATA"}) qputenv(name, home.path().toLocal8Bit());
    QCoreApplication::setApplicationName(u"kumori-crisp-test"_s);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Null);
    QGuiApplication app(argc, argv);
    for (const QString& f : QDir(u":/assets/fonts"_s).entryList({u"*.ttf"_s})) QFontDatabase::addApplicationFont(u":/assets/fonts/"_s + f);
    QGuiApplication::setFont(QFont(u"Kumori Text"_s));
    CrispTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "crisp_test.moc"
