// The stats, asked for something else while they are still on their way, as fast as a hand can and at
// any moment. Nothing is drawn: each frame is worked out here, with the outline as glass.frag has it,
// and compared with the ones next to it. A thing that moves changes much in one frame only between two
// others that change about as much. A thing that jumps does not.
#include "stream/Engine.h"
#include "ui/Images.h"
#include "ui/Shell.h"
#include "ui/Spring.h"

#include <QAnimationDriver>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QSGRendererInterface>
#include <QTemporaryDir>
#include <QTest>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace Qt::StringLiterals;
using namespace kumori;

namespace {

// The clock is the test's own, so whatever Qt would move by itself stands still.
class Still : public QAnimationDriver {
    void advance() override {}
};

struct Glassy {
    QVector4D a, b, c, sinkAt, sink, slitAt, slit;
    QVector3D sunk;
    QPointF corners, melt;
    double radius = 24, aside = 0;

    static double mix(double x, double y, double t) { return x + (y - x) * t; }
    static double piece(QPointF p, const QVector4D& s, double r)
    {
        r = std::min(r, 0.5 * std::min<double>(s.z(), s.w()));
        const double qx = std::abs(p.x() - s.x() - s.z() * 0.5) - s.z() * 0.5 + r, qy = std::abs(p.y() - s.y() - s.w() * 0.5) - s.w() * 0.5 + r;
        return std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) + std::min(std::max(qx, qy), 0.0) - r;
    }
    static double joined(double a, double b, double k)
    {
        k = std::max(k, 1e-3);
        const double h = std::clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
        return mix(b, a, h) - k * h * (1 - h);
    }
    static QPointF undrawn(QPointF p, const QVector4D& to, const QVector4D& by, double off)
    {
        const double vx = p.x() - to.x(), vy = p.y() - to.y(), s = vx * to.z() + vy * to.w(), n = -vx * to.w() + vy * to.z();
        const double t = std::clamp(s / by.z(), 0.0, 1.0), full = mix(1, t * t * (3 - 2 * t), by.x()), was = by.y() + (s < 0 ? s * 0.5 : s);
        const double side = off + (n - off * full) / mix(by.w(), 1, full);
        return {to.x() + to.z() * was - to.w() * side, to.y() + to.w() * was + to.z() * side};
    }
    template<typename F>
    static double measured(QPointF p, const F& f)
    {
        const double d = f(p);
        return d / std::max(std::hypot(f(p + QPointF(1, 0)) - d, f(p + QPointF(0, 1)) - d), 1e-4);
    }
    bool sinks() const { return sink.x() > 0 || sunk.x() > 0; }
    QPointF loose(QPointF p) const { return sinks() ? undrawn(p, sinkAt, {sunk.x(), sunk.y(), sink.z(), sink.w()}, 0) : p; } // for the second and third
    double first(QPointF p) const { return piece(sinks() ? undrawn(p, sinkAt, sink, 0) : p, a, radius); }
    double others(QPointF p) const
    {
        const QPointF q = slit.x() > 0 ? undrawn(loose(p), slitAt, slit, aside) : loose(p);
        const double s = piece(q, b, corners.x());
        return c.z() > 0 ? joined(s, piece(q, c, corners.y()), melt.y()) : s;
    }
    double parted(QPointF p) const
    {
        return joined(measured(p, [&](QPointF q) { return first(q); }), measured(p, [&](QPointF q) { return others(q); }), 20 * std::max(sink.x(), sunk.x()));
    }
    double all(QPointF p) const
    {
        const QPointF q = loose(p);
        double s = first(p);
        if (b.z() > 0) s = joined(s, piece(q, b, corners.x()), melt.x());
        if (c.z() > 0) s = joined(s, piece(q, c, corners.y()), melt.y());
        return s;
    }
    // And outside the card and what hangs on it.
    double card(QPointF p) const
    {
        if (b.z() <= 0 && c.z() <= 0) return 1e9;
        return measured(p, [&](QPointF o) {
            const QPointF q = slit.x() > 0 ? undrawn(loose(o), slitAt, slit, aside) : loose(o);
            const double s = b.z() > 0 ? piece(q, b, corners.x()) : 1e9;
            return c.z() > 0 ? std::min(s, piece(q, c, corners.y())) : s;
        });
    }
    // How far outside the glass a place is.
    double at(QPointF p) const
    {
        if (slit.x() > 0) {
            if (sinks()) return mix(measured(p, [&](QPointF q) { return joined(first(q), others(q), melt.x()); }), parted(p), sunk.z());
            return joined(first(p), measured(p, [&](QPointF q) { return others(q); }), 0);
        }
        if (!sinks()) return all(p);
        const double s = measured(p, [&](QPointF q) { return all(q); });
        return sunk.z() > 0 && b.z() > 0 ? mix(s, parted(p), sunk.z()) : s;
    }
};

struct Word {
    const QObject* who;
    QString text;
    QPointF from, to; // the middle of its two ends
    double shown = 0;
};
constexpr int Cell = 8;
struct Look {
    std::vector<float> glass;
    QList<Word> words;
    double card = 0; // how much of the screen the card covers
    double bare = 0; // words on the bare game
};

} // namespace

class StatsTest : public QObject {
    Q_OBJECT

    Still m_still;
    QQmlEngine m_engine;
    QQuickWindow m_window;
    QQuickItem* m_stats = nullptr;
    QObject* m_had = nullptr;
    QList<QPointer<Spring>> m_springs; // some go with what they move
    Settings* m_settings = nullptr;
    static constexpr double W = 1920, H = 1080;

    // ---- One run ----
    struct Fault { QString what; double at, much; };
    QList<Fault> m_faults;
    std::vector<Look> m_last;
    std::vector<double> m_glass;
    QList<QHash<const QObject*, std::pair<double, double>>> m_moved; // of words: place and strength
    double m_now = 0;
    static constexpr double step = 1.0 / 120;

    void gather()
    {
        QQuickItem* item = plate()->property("item").value<QQuickItem*>();
        if (item == m_had && !m_springs.isEmpty()) return;
        m_had = item;
        m_springs.clear();
        for (auto* s : m_stats->findChildren<Spring*>()) m_springs.append(s);
        if (item) for (auto* s : item->findChildren<Spring*>()) if (!m_springs.contains(s)) m_springs.append(s);
    }
    QQuickItem* plate() const
    {
        for (auto* c : m_stats->childItems()) if (c->inherits("QQuickLoader")) return c;
        return nullptr;
    }
    bool frame()
    {
        gather();
        bool any = false;
        const auto springs = m_springs;
        for (const auto& s : springs) if (s && s->moving()) { s->frame(step); any |= s && !(s->parent() && s->parent()->property("on").isValid() && s->parent()->property("name").isValid()); } // but for the light on the rig's name, which takes its time
        return any;
    }

    Look look() const
    {
        Look l;
        const bool left = m_stats->property("leftward").toBool();
        QQuickItem* p = plate();
        const int nx = 80, ny = int(H) / Cell;
        l.glass.assign(nx * ny, 0);
        auto* body = p->property("item").value<QQuickItem*>();
        if (!body || p->opacity() <= 0) return l;
        QQuickItem* g = nullptr;
        for (auto* c : body->childItems()) if (c->property("sinkAt").isValid() && c->property("shapeA").isValid()) g = c;
        Glassy s;
        const auto v = [&](const char* n) { return g->property(n).value<QVector4D>(); };
        s.a = v("shapeA"), s.b = v("shapeB"), s.c = v("shapeC"), s.sinkAt = v("sinkAt"), s.sink = v("sink"), s.slitAt = v("slitAt"), s.slit = v("slit"), s.sunk = g->property("sunk").value<QVector3D>();
        s.corners = g->property("corners").toPointF(), s.melt = g->property("melt").toPointF(), s.radius = g->property("radius").toDouble(), s.aside = g->property("aside").toDouble();
        const QPointF off = QPointF(p->x() + g->x(), p->y() + g->y());
        const QRectF reach(0, 0, g->width(), g->height());
        const double x0 = left ? 0 : W - nx * Cell;
        for (int y = 0; y < ny; ++y) for (int x = 0; x < nx; ++x) {
            const QPointF at = QPointF(x0 + (x + 0.5) * Cell, (y + 0.5) * Cell) - off;
            if (reach.contains(at)) l.card += std::clamp(0.5 - s.card(at) / Cell, 0.0, 1.0) * Cell * Cell;
            if (reach.contains(at)) l.glass[y * nx + x] = float(std::clamp(0.5 - s.at(at) / Cell, 0.0, 1.0) * p->opacity());
        }
        std::function<void(QQuickItem*, double, QRectF)> walk = [&](QQuickItem* i, double shown, QRectF cut) {
            shown *= i->opacity();
            if (!i->isVisible() || shown < 0.01) return;
            if (i->clip()) cut &= i->mapRectToItem(m_stats, QRectF(0, 0, i->width(), i->height()));
            if (i->inherits("QQuickText") && !i->property("text").toString().isEmpty()) {
                const double w = std::min(i->property("contentWidth").toDouble(), i->width());
                const double x = i->property("horizontalAlignment").toInt() == Qt::AlignRight ? i->width() - w : 0;
                Word word{i, i->property("text").toString(), i->mapToItem(m_stats, QPointF(x, i->height() / 2)), i->mapToItem(m_stats, QPointF(x + w, i->height() / 2)), shown};
                for (const QPointF& e : {word.from, word.to, (word.from + word.to) / 2})
                    if (cut.contains(e) && QRectF(0, 0, W, H).contains(e)) l.bare = std::max(l.bare, shown * std::clamp((s.at(e - off)) / 6, 0.0, 1.0));
                l.words.append(word);
            }
            for (auto* c : i->childItems()) walk(c, shown, cut);
        };
        walk(p, 1, QRectF(-1e4, -1e4, 3e4, 3e4));
        return l;
    }
    static double change(const Look& a, const Look& b)
    {
        double sum = 0;
        for (std::size_t i = 0; i < a.glass.size(); ++i) sum += std::abs(a.glass[i] - b.glass[i]);
        return sum * Cell * Cell;
    }

    std::vector<double> m_card;
    void begin() { m_card.clear(), m_faults.clear(), m_last.clear(), m_glass.clear(), m_moved.clear(), m_now = 0; }
    // A frame has been: is the one before it out of line with the two next to it?
    void judge()
    {
        m_last.push_back(look());
        m_card.push_back(m_last.back().card);
        if (m_last.size() > 2) m_last.erase(m_last.begin());
        if (m_last.size() < 2) return;
        const Look &a = m_last[0], &b = m_last[1];
        m_glass.push_back(change(a, b));
        QHash<const QObject*, std::pair<double, double>> moved;
        const auto pair = [&](const Look& x, const Look& y, bool both) {
            for (const Word& w : x.words) {
                const Word* o = nullptr;
                for (const Word& n : y.words) if (n.who == w.who) o = &n;
                if (!o) moved[w.who] = {0, w.shown};
                else if (both) moved[w.who] = {w.text == o->text ? std::max(QLineF(w.from, o->from).length(), QLineF(w.to, o->to).length()) : 0, std::abs(w.shown - o->shown)};
            }
        };
        pair(a, b, true), pair(b, a, false);
        m_moved.append(moved);
        if (b.bare > 0.25) m_faults.append({u"words on the bare game"_s, m_now, b.bare});
        const auto n = m_glass.size();
        if (n < 3) return;
        const double jump = m_glass[n - 2] - 1.25 * std::max(m_glass[n - 1], m_glass[n - 3]);
        if (jump > 900) m_faults.append({u"glass"_s, m_now - step, jump});
        const auto &p = m_moved[m_moved.size() - 3], &q = m_moved[m_moved.size() - 2], &r = m_moved.last();
        const auto lit = [&](const QObject* who) { return std::ranges::any_of(a.words, [&](const Word& w) { return w.who == who && w.shown > 0.1; }); };
        for (auto i = q.cbegin(); i != q.cend(); ++i) {
            const auto o = p.value(i.key()), e = r.value(i.key());
            if (const double by = i->first - 1.25 * std::max(o.first, e.first); by > 4 && lit(i.key())) m_faults.append({u"words moved: "_s + i.key()->property("text").toString(), m_now - step, by});
            if (const double by = i->second - 1.25 * std::max(o.second, e.second); by > 0.13) m_faults.append({u"words lit or gone: "_s + i.key()->property("text").toString(), m_now - step, by});
        }
        if (m_moved.size() > 4) m_moved.removeFirst();
    }
    void run(double seconds)
    {
        for (const double end = m_now + seconds; m_now < end - 1e-9;) { frame(); m_now += step; judge(); }
    }
    // Until nothing moves. Says how long that took, or -1.
    double rest()
    {
        const double from = m_now;
        while (m_now < from + 6) {
            const bool any = frame();
            m_now += step;
            judge();
            if (!any) { run(3 * step); return m_now - from; }
        }
        return -1;
    }
    void skip() { for (int i = 0; i < 4000 && frame(); ++i) { } }

    void corner(const QString& c) { m_settings->setStatsCorner(c); skip(); }
    void wrong(bool w)
    {
        StreamStats s;
        s.width = 2560, s.height = 1440, s.targetFps = 120, s.refreshHz = 120, s.fps = s.shownFps = 119.6, s.decodedFps = 120, s.rttMs = w ? 95 : 14, s.jitterMs = 0.8, s.decodeMs = 2.4;
        s.mbps = 48.2, s.lossPct = 0.02, s.codec = u"AV1"_s, s.ageMs = 5.1, s.bits = 10;
        auto* shell = Shell::instance();
        shell->player()->showFixture(Player::Phase::Live, {}, 0, shell->model()->hero(), s, false);
        m_stats->setProperty("wrong", w);
        skip();
    }
    void ask(const QString& kind) { m_settings->setStats(kind); }
    // As they are once all has come to rest by a way that nothing cut short.
    Look calm(const QString& kind)
    {
        ask(u"off"_s); skip();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); // what is gone, as nothing else here clears it away
        if (kind != u"off") { ask(u"compact"_s); skip(); }
        if (kind == u"detailed") { ask(kind); skip(); }
        return look();
    }
    QString same(const Look& a, const Look& b) const
    {
        if (change(a, b) > 40) return u"other glass: %1"_s.arg(change(a, b));
        if (a.words.size() != b.words.size()) return u"%1 words, not %2"_s.arg(a.words.size()).arg(b.words.size());
        for (int i = 0; i < a.words.size(); ++i) {
            const Word &x = a.words[i], &y = b.words[i];
            if (x.text != y.text || QLineF(x.from, y.from).length() + QLineF(x.to, y.to).length() > 0.5 || std::abs(x.shown - y.shown) > 0.02) return u"\"%1\" is not where or how it was"_s.arg(x.text);
        }
        return {};
    }

    // The next one, as Ctrl+N has it.
    static QString after(const QString& kind) { return kind == u"off" ? u"compact"_s : kind == u"compact" ? u"detailed"_s : u"off"_s; }
    // Asks for one after another, each so many ms after the last, and says what was wrong on the way or in the end.
    QString press(const QString& from, const QList<std::pair<int, QString>>& asked)
    {
        if (!m_calm.contains(asked.last().second)) m_calm[asked.last().second] = calm(asked.last().second);
        calm(from);
        begin();
        run(3 * step);
        QString said = from;
        for (const auto& [ms, kind] : asked) {
            run(ms / 1000.0);
            ask(kind);
            said += u", %1 ms, %2"_s.arg(ms).arg(kind);
        }
        if (rest() < 0) return said + u": never comes to rest"_s;
        if (const QString s = same(m_calm[asked.last().second], look()); !s.isEmpty()) return said + u": in the end, "_s + s;
        if (m_faults.isEmpty()) return {};
        const Fault& f = m_faults.first();
        return u"%1: %2 at %3 s, by %4"_s.arg(said, f.what).arg(f.at, 0, 'f', 3).arg(f.much, 0, 'f', 2);
    }
    QHash<QString, Look> m_calm;
    void places()
    {
        QTest::addColumn<QString>("corner");
        QTest::addColumn<bool>("warns");
        for (const char* c : {"topLeft", "topRight", "bottomLeft", "bottomRight"})
            for (const bool w : {false, true}) QTest::addRow("%s%s", c, w ? ", something wrong" : "") << QString::fromLatin1(c) << w;
    }
    void go()
    {
        QFETCH_GLOBAL(QString, corner);
        QFETCH_GLOBAL(bool, warns);
        m_calm.clear();
        this->corner(corner);
        wrong(warns);
    }

private slots:
    void initTestCase_data() { places(); }
    void initTestCase()
    {
        m_still.install();
        installImages(&m_engine);
        auto* shell = Shell::instance();
        shell->setDemo();
        shell->model()->useFixtures(u"running"_s);
        m_settings = shell->settings();
        QQmlComponent c(&m_engine);
        c.loadFromModule("Kumori", "StreamStats");
        m_stats = qobject_cast<QQuickItem*>(c.create());
        QVERIFY2(m_stats, qPrintable(c.errorString()));
        auto* page = new QQuickItem(m_window.contentItem());
        page->setSize({W, H});
        m_stats->setParentItem(page);
        ask(u"off"_s);
        m_stats->setProperty("shown", true);
    }
    void cleanupTestCase() { delete m_stats; }

    // Left alone, from each to each.
    void leftAlone()
    {
        go();
        for (const auto& from : {u"off"_s, u"compact"_s, u"detailed"_s}) for (const auto& to : {u"off"_s, u"compact"_s, u"detailed"_s})
            if (from != to) if (const QString s = press(from, {{0, to}}); !s.isEmpty()) QFAIL(qPrintable(s));
    }
    // Pressed twice, the second time at any moment of what the first began.
    void pressedTwice()
    {
        go();
        for (const auto& from : {u"off"_s, u"compact"_s, u"detailed"_s}) for (int ms = 20; ms < 1500; ms += 130)
            if (const QString s = press(from, {{0, after(from)}, {ms, after(after(from))}}); !s.isEmpty()) QFAIL(qPrintable(s));
    }
    // The card on its way out goes on as if left alone, although the line comes back meanwhile, or goes again.
    void neverBack()
    {
        go();
        for (const auto& first : {u"off"_s, u"compact"_s}) {
            press(u"detailed"_s, {{0, first}});
            const std::vector<double> alone = m_card;
            const QString next = first == u"off" ? u"compact"_s : u"off"_s;
            for (int ms = 25; ms < 900; ms += 125) for (const bool again : {false, true}) {
                QList<std::pair<int, QString>> asked{{0, first}, {ms, next}};
                if (again) asked.append({90, first});
                if (const QString s = press(u"detailed"_s, asked); !s.isEmpty()) QFAIL(qPrintable(s));
                for (std::size_t i = 0; i < m_card.size(); ++i)
                    if (const double most = i < alone.size() ? alone[i] : 0; m_card[i] > most + 1500)
                        QFAIL(qPrintable(u"%1, %2 ms, %3%4: at %5 s the card covers %6, and left alone %7"_s.arg(first).arg(ms).arg(next, again ? u", and again"_s : QString()).arg(double(i) * step).arg(m_card[i]).arg(most)));
            }
        }
    }
    // And over and over, now and then with a choice made in Settings between. KUMORI_SEED is where chance begins,
    // KUMORI_RUNS how often.
    void overAndOver()
    {
        go();
        const int runs = qEnvironmentVariableIntValue("KUMORI_RUNS");
        QRandomGenerator any(quint32(qEnvironmentVariableIntValue("KUMORI_SEED")) + 7);
        int bad = 0;
        QString first;
        const int all = runs ? runs : 20;
        for (int n = 0; n < all; ++n) {
            const QStringList kinds{u"off"_s, u"compact"_s, u"detailed"_s};
            const QString from = kinds[any.bounded(3)];
            const bool settings = any.bounded(3) == 0;
            const int pace = 40 + any.bounded(500);
            QList<std::pair<int, QString>> asked;
            for (int i = 2 + any.bounded(9); i > 0; --i) {
                QString next = after(asked.isEmpty() ? from : asked.last().second);
                if (settings && any.bounded(2)) next = after(next);
                asked.append({asked.isEmpty() ? 0 : 20 + any.bounded(pace), next});
            }
            if (const QString s = press(from, asked); !s.isEmpty()) if (!bad++) first = s;
        }
        QVERIFY2(!bad, qPrintable(u"%1 of %2, the first: %3"_s.arg(bad).arg(all).arg(first)));
    }
    // To another corner on the way, it ends as it should there.
    void elsewhere()
    {
        go();
        QFETCH_GLOBAL(QString, corner);
        QRandomGenerator any(11);
        for (int n = 0; n < 6; ++n) {
            const QStringList corners{u"topLeft"_s, u"topRight"_s, u"bottomLeft"_s, u"bottomRight"_s};
            QString kind = u"detailed"_s, to;
            calm(kind);
            for (int i = 0; i < 6; ++i) {
                for (int f = any.bounded(60); f > 0; --f) frame();
                if (any.bounded(2)) ask(kind = after(kind)); else m_settings->setStatsCorner(to = corners[any.bounded(4)]);
            }
            skip();
            const Look had = look();
            const QString s = same(calm(kind), had);
            QVERIFY2(s.isEmpty(), qPrintable(u"%1, %2 in %3: %4"_s.arg(n).arg(kind, to, s)));
            this->corner(corner);
        }
    }
};

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_OFFSCREEN_NO_GLX", "1");
    QTemporaryDir home;
    for (const char* name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "APPDATA", "LOCALAPPDATA"}) qputenv(name, home.path().toLocal8Bit());
    QCoreApplication::setApplicationName(u"kumori-stats-test"_s);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Null);
    QGuiApplication app(argc, argv);
    for (const QString& f : QDir(u":/assets/fonts"_s).entryList({u"*.ttf"_s})) QFontDatabase::addApplicationFont(u":/assets/fonts/"_s + f);
    QGuiApplication::setFont(QFont(u"Kumori Text"_s));
    StatsTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "stats_test.moc"
