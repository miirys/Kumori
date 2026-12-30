// What moves under glass has to glide there as it does beside it. The whole interface runs with a
// pretend stream whose finely detailed picture goes along by whole dots, so that what the glass shows
// of it has to go along by just as much and change in nothing else. It needs a graphics driver, but one
// that runs on the processor will do.
// WINDOW=1920x1080, STREAM=2560x1440, STEP=3 (dots a picture), KEEP=folder keeps what it saw.
#include <QtCore>
#include <QtGui>
#include <QtQml>
#include <QtQuick>
#include <QtTest>

#include "app/AppModel.h"
#include "stream/media/PictureFeed.h"
#include "ui/Images.h"
#include "ui/Shell.h"
#include "ui/StreamPicture.h"

extern "C" {
#include <libavutil/frame.h>
}

#include <cmath>
#include <functional>

using namespace Qt::StringLiterals;
using namespace kumori;

namespace {

QQuickWindow* window = nullptr;
Shell* shell = nullptr;
int number(const char* name, int otherwise) { bool ok = false; const int n = qEnvironmentVariableIntValue(name, &ok); return ok ? n : otherwise; }
QSize sizeOf(const char* name, QSize otherwise)
{
    const auto parts = qEnvironmentVariable(name).split(u'x');
    return parts.size() == 2 ? QSize(parts[0].toInt(), parts[1].toInt()) : otherwise;
}

// Leaves, grass, wires and signs, over large soft shapes.
QImage world(QSize size)
{
    QImage i(size, QImage::Format_RGB32);
    QRandomGenerator random{7};
    QPainter p(&i);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, size.height());
    sky.setColorAt(0, QColor(120, 150, 180));
    sky.setColorAt(0.45, QColor(90, 110, 90));
    sky.setColorAt(1, QColor(50, 60, 40));
    p.fillRect(i.rect(), sky);
    const auto any = [&](double n) { return random.generateDouble() * n; };
    p.setPen(Qt::NoPen);
    for (int n = 0; n < size.width() / 12; ++n) {
        p.setBrush(QColor::fromHsv(int(any(360)), 40 + int(any(120)), 40 + int(any(190)), 110));
        const double r = 30 + any(130);
        p.drawEllipse(QPointF(any(size.width()), any(size.height())), r, r * (0.4 + any(1)));
    }
    for (int n = 0; n < size.width() * size.height() / 90; ++n) {
        const QPointF at(any(size.width()), any(size.height()));
        const double tall = 3 + any(14), lean = any(10) - 5;
        p.setPen(QPen(QColor::fromHsv(50 + int(any(70)), 60 + int(any(140)), any(1) < 0.3 ? 200 + int(any(55)) : 20 + int(any(120))), 0.8 + any(1.2)));
        p.drawLine(at, at + QPointF(lean, -tall));
    }
    for (int n = 0; n < size.height() / 90; ++n) {
        p.setPen(QPen(n % 2 ? QColor(235, 235, 225) : QColor(20, 20, 24), 1.4));
        const double y = any(size.height());
        p.drawLine(QPointF(0, y), QPointF(size.width(), y + any(160) - 80));
    }
    QFont font(u"Kumori Text"_s);
    for (int n = 0; n < size.width() / 60; ++n) {
        font.setPixelSize(12 + int(any(30)));
        p.setFont(font);
        p.setPen(any(1) < 0.5 ? QColor(250, 250, 245) : QColor(15, 15, 18));
        p.drawText(QPointF(any(size.width()), any(size.height())), u"Kumori 24 km"_s);
    }
    p.end();
    return i.convertToFormat(QImage::Format_RGB32);
}

FramePtr part(const QImage& of, QPoint at, QSize size)
{
    FramePtr f(av_frame_alloc());
    f->format = AV_PIX_FMT_NV12;
    f->width = size.width();
    f->height = size.height();
    f->colorspace = AVCOL_SPC_BT709;
    f->color_range = AVCOL_RANGE_JPEG;
    f->chroma_location = AVCHROMA_LOC_TOPLEFT;
    av_frame_get_buffer(f.get(), 0);
    for (int y = 0; y < size.height(); ++y) {
        const auto* from = reinterpret_cast<const QRgb*>(of.constScanLine(at.y() + y)) + at.x();
        auto* to = f->data[0] + y * f->linesize[0];
        auto* uv = y % 2 ? nullptr : f->data[1] + y / 2 * f->linesize[1];
        for (int x = 0; x < size.width(); ++x) {
            const double r = qRed(from[x]), g = qGreen(from[x]), b = qBlue(from[x]), l = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            to[x] = std::uint8_t(l + 0.5);
            if (!uv || x % 2) continue;
            uv[x] = std::uint8_t(std::clamp((b - l) / 1.8556 + 128.5, 0.0, 255.0));
            uv[x + 1] = std::uint8_t(std::clamp((r - l) / 1.5748 + 128.5, 0.0, 255.0));
        }
    }
    return f;
}

void each(QQuickItem* in, const std::function<void(QQuickItem*)>& what)
{
    what(in);
    for (QQuickItem* c : in->childItems()) each(c, what);
}

} // namespace

class GlassTest : public QObject {
    Q_OBJECT

    QSize m_stream, m_size;
    QImage m_world;
    int m_step = 3, m_count = 24;
    QString m_keep = qEnvironmentVariable("KEEP");

    PictureFeed* feed() { return shell->player()->feed().get(); }
    QQuickItem* m_ground = nullptr; // what a page has under the tabs, where there is no stream
    QImage look(int n)
    {
        if (m_ground) {
            m_ground->setX(-n * m_step / m_ground->mapRectToScene({0, 0, 1, 1}).width());
            return window->grabWindow().convertToFormat(QImage::Format_RGB32);
        }
        const qint64 before = feed()->presented();
        feed()->offer(part(m_world, {n * m_step, 0}, m_stream));
        for (int i = 0; i < 400 && feed()->presented() == before; ++i) QTest::qWait(5);
        return window->grabWindow().convertToFormat(QImage::Format_RGB32);
    }
    // The flat middle of a piece of glass, without anything that lies on it: the largest, or the one in
    // the middle, or the tabs'.
    enum Which { Largest, Central, Tabs };
    QRect bare(Which which)
    {
        QQuickItem* found = nullptr;
        double most = -1e9;
        each(window->contentItem(), [&](QQuickItem* i) {
            if (!i->isVisible() || !i->property("shapeA").isValid() || !i->property("tint").isValid() || !i->property("under").value<QQuickItem*>() || i->width() * i->height() < (which == Tabs ? 20000 : 60000) || !i->property("glow").isValid()) return;
            const double much = which == Central ? -QLineF(i->mapToScene(i->boundingRect().center()), QPointF(window->width(), window->height()) / 2).length() : i->width() * i->height();
            if (much > most) most = much, found = i;
        });
        if (!found) return {};
        QQuickItem* inner = found;
        for (QQuickItem* up = found->parentItem(); up && up->width() < 1.5 * found->width() && up->height() < 1.5 * std::max(found->height(), 1.0); inner = up, up = up->parentItem()) for (QQuickItem* c : up->childItems()) if (c != inner) c->setOpacity(0);
        for (QQuickItem* c : found->childItems()) if (c->childItems().size() > 1) c->setOpacity(0);
        const auto b = found->property("shapeB").value<QVector4D>();
        const QRectF in = b.z() > 0 ? QRectF(b.x(), b.y(), b.z(), b.w()) : QRectF(0, 0, found->width(), found->height());
        return found->mapRectToScene((which == Tabs ? in.adjusted(24, 21, -24, -21) : in.adjusted(46, 46, -46, -46))).toAlignedRect();
    }
    // By squares of eight dots, which takes out the steps between two levels.
    static std::vector<double> squares(const QImage& i, QRect r)
    {
        std::vector<double> out;
        for (int y = r.top(); y + 7 <= r.bottom(); y += 8) for (int x = r.left(); x + 7 <= r.right(); x += 8) {
            double c[3]{};
            for (int v = 0; v < 8; ++v) for (int u = 0; u < 8; ++u) { const QRgb p = i.pixel(x + u, y + v); c[0] += qRed(p), c[1] += qGreen(p), c[2] += qBlue(p); }
            for (double v : c) out.push_back(v / 64);
        }
        return out;
    }
    // COST=1: how long a frame takes to draw as it is now. On a processor this only says which of two is less.
    void cost(const char* name)
    {
        const FramePtr two[] = {part(m_world, {}, m_stream), part(m_world, {m_step, 0}, m_stream)};
        QMutex lock;
        QElapsedTimer clock;
        std::vector<double> times;
        const auto starts = connect(window, &QQuickWindow::beforeRendering, this, [&] { clock.start(); }, Qt::DirectConnection);
        const auto ends = connect(window, &QQuickWindow::frameSwapped, this, [&] {
            if (auto* context = QOpenGLContext::currentContext()) context->functions()->glFinish();
            const QMutexLocker hold(&lock);
            times.push_back(double(clock.nsecsElapsed()) / 1e6);
        }, Qt::DirectConnection);
        for (int n = 0; n < 120; ++n) {
            const qint64 before = feed()->presented();
            if (m_ground) { m_ground->setX(m_ground->x() - 1); QTest::qWait(40); continue; }
            feed()->offer(FramePtr(av_frame_clone(two[n % 2].get())));
            for (int i = 0; i < 400 && feed()->presented() == before; ++i) QTest::qWait(2);
        }
        disconnect(starts);
        disconnect(ends);
        const QMutexLocker hold(&lock);
        if (times.empty()) return;
        std::ranges::sort(times);
        qInfo("%s: %.2f ms a frame", name, times[times.size() / 2]);
    }
    // How much changes from one picture to the next besides going along, against how much there is to see.
    void steady(const char* name, Which which = Largest)
    {
        const QRect at = bare(which);
        QVERIFY(at.width() > 60 && at.height() >= 16);
        QTest::qWait(1500);
        const double scale = double(m_size.width()) / m_stream.width();
        const int by = int(std::lround(m_step * scale));
        QVERIFY2(std::abs(by - m_step * scale) < 1e-6, "the picture has to go along by whole dots of the window");
        const QRect part = at.adjusted(0, 0, -by, 0);
        std::vector<double> before;
        double off = 0, worst = 0, contrast = 0;
        for (int n = 0; n < m_count; ++n) {
            const QImage now = look(n);
            if (!m_keep.isEmpty()) now.save(QDir(m_keep).filePath(u"%1-%2.png"_s.arg(QString::fromLatin1(name)).arg(n, 3, 10, u'0')));
            const auto here = squares(now, part);
            double one = 0, mean[3]{};
            if (n) for (std::size_t i = 0; i < here.size(); ++i) one += std::pow(here[i] - before[i], 2);
            for (std::size_t i = 0; i < here.size(); ++i) mean[i % 3] += here[i] / (double(here.size()) / 3);
            for (std::size_t i = 0; i < here.size(); ++i) contrast += std::pow(here[i] - mean[i % 3], 2) / double(here.size() * std::size_t(m_count));
            worst = std::max(worst, std::sqrt(one / double(here.size())));
            off += one / double(here.size() * std::size_t(m_count - 1));
            before = squares(now, part.translated(by, 0)); // where it should be next
        }
        contrast = std::sqrt(contrast);
        const double shakes = std::sqrt(off);
        qInfo("%s: %d,%d %dx%d, shakes %.3f of 255 (worst %.3f), contrast %.3f, share %.1f %%", name, at.x(), at.y(), at.width(), at.height(), shakes, worst, contrast, 100 * shakes / contrast);
        if (qEnvironmentVariableIsSet("COST")) cost(name);
        QVERIFY2(qEnvironmentVariableIsSet("TELL") || shakes < 0.15 * contrast, "it shakes");
    }

private slots:
    void initTestCase()
    {
        m_size = sizeOf("WINDOW", {1920, 1080});
        m_stream = sizeOf("STREAM", m_size);
        m_step = number("STEP", 3);
        m_count = number("COUNT", 24);
        m_world = world({m_stream.width() + m_step * m_count + 4, m_stream.height()});
        shell = Shell::instance();
        shell->setStartPage(u"home"_s);
        shell->setWindowed(u"%1x%2"_s.arg(m_size.width()).arg(m_size.height()));
        shell->setDemo();
        shell->model()->useFixtures(qEnvironmentVariable("FIXTURE", u"home"_s));
        auto* engine = new QQmlApplicationEngine(this);
        installImages(engine);
        connect(engine, &QQmlApplicationEngine::objectCreated, this, [](QObject* made) {
            window = qobject_cast<QQuickWindow*>(made);
            if (window) shell->attach(window);
        });
        engine->loadFromModule("Kumori", "Main");
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        QTest::qWait(1500);
    }
    void tabs()
    {
        QQuickItem* bar = nullptr;
        each(window->contentItem(), [&](QQuickItem* i) { if (i->property("tabRadius").isValid()) bar = i; });
        QVERIFY(bar);
        auto* ground = bar->property("ground").value<QQuickItem*>();
        QVERIFY(ground);
        class Provider : public QQuickImageProvider {
        public:
            explicit Provider(QImage i) : QQuickImageProvider(Image), image(std::move(i)) {}
            QImage requestImage(const QString&, QSize* size, const QSize&) override { *size = image.size(); return image; }
            QImage image;
        };
        auto* engine = qmlEngine(bar);
        engine->addImageProvider(u"world"_s, new Provider(m_world));
        QQmlComponent c(engine);
        c.setData("import QtQuick\nImage { source: 'image://world/a'; z: 1000 }", {});
        std::unique_ptr<QQuickItem> made(qobject_cast<QQuickItem*>(c.create()));
        QVERIFY(made);
        made->setParentItem(ground);
        made->setSize(m_world.size() / ground->mapRectToScene({0, 0, 1, 1}).width());
        m_ground = made.get();
        QTest::qWait(500);
        steady("tabs", Tabs);
        m_ground = nullptr;
        // What lies still does not change either while the part that is copied moves over it.
        QQmlComponent g(engine);
        g.setData("import QtQuick\nimport Kumori\nItem { id: all; anchors.fill: parent; property real along: 0; property alias page: behind.page\n"
                  "Behind { id: behind; area: Qt.rect(500 + all.along, 400 + all.along / 3, 700, 500) }\n"
                  "Glass { x: 620; y: 500; width: 460; height: 340; liquid: true; under: behind.clear; over: behind.frost; tint: 0.4 } }", {});
        std::unique_ptr<QQuickItem> pane(qobject_cast<QQuickItem*>(g.createWithInitialProperties({{u"page"_s, QVariant::fromValue(ground)}})));
        QVERIFY2(pane, qPrintable(g.errorString()));
        pane->setParentItem(ground->parentItem());
        QTest::qWait(300);
        const QRect in = pane->mapRectToScene({680, 560, 340, 220}).toAlignedRect();
        std::vector<double> before;
        double most = 0, all = 0;
        for (int n = 0; n < 60; ++n) {
            pane->setProperty("along", n);
            const auto here = squares(window->grabWindow().convertToFormat(QImage::Format_RGB32), in);
            if (n) for (std::size_t i = 0; i < here.size(); ++i) {
                most = std::max(most, std::abs(here[i] - before[i]));
                all += std::pow(here[i] - before[i], 2) / double(here.size() * 59);
            }
            before = here;
        }
        qInfo("under a part that moves: %.3f of 255, at most %.3f", std::sqrt(all), most);
    }
    void stream()
    {
        StreamStats s;
        s.width = m_stream.width(), s.height = m_stream.height(), s.targetFps = 120;
        shell->player()->showFixture(Player::Phase::Live, {}, 0, shell->model()->hero(), s, false);
        feed()->offer(part(m_world, {}, m_stream));
        QTest::qWait(1500);
        // The pretend stream's own still lies over the picture.
        each(window->contentItem(), [&](QQuickItem* i) {
            if (!qobject_cast<StreamPicture*>(i)) return;
            qobject_cast<StreamPicture*>(i)->warm();
            for (QQuickItem* c : i->parentItem()->childItems()) if (c != i) c->setVisible(false);
            QCOMPARE(qobject_cast<StreamPicture*>(i)->streamSize(), m_stream);
        });
    }
    void stats()
    {
        const bool compact = qEnvironmentVariableIsSet("COMPACT");
        for (int i = 0; i < (compact ? 1 : 2); ++i) shell->settings()->cycleStats();
        QTest::qWait(3000);
        steady("stats");
    }
    void menu()
    {
        shell->player()->setMenuOpen(true);
        QTest::qWait(3000);
        steady("menu");
    }
    // Filters have copies of the picture of their own, and a shader that reads around each dot.
    void filtered()
    {
        auto* filters = shell->filters();
        for (const auto& [id, slider, value] : {std::tuple{u"details"_s, u"clarity"_s, 60.0}, {u"sharpen"_s, u"amount"_s, 60.0}}) {
            filters->add(id);
            filters->set(id, slider, value);
        }
        QTest::qWait(500);
        steady("filtered");
        for (const auto& id : {u"details"_s, u"sharpen"_s}) filters->remove(id);
    }
    // Glass and what lies beside it are of the same picture, in every frame that goes to the screen.
    void together()
    {
        const QRect at = bare(Largest);
        const QPoint in = at.center(), out(m_size.width() - 40, m_size.height() / 2);
        const auto plain = [&](int level) { QImage i(m_stream, QImage::Format_RGB32); i.fill(QColor(level, level, level)); return part(i, {}, m_stream); };
        const FramePtr dark = plain(10), light = plain(70);
        std::vector<std::pair<int, int>> seen;
        QMutex lock;
        const auto look = connect(window, &QQuickWindow::afterRendering, this, [&] {
            auto* gl = QOpenGLContext::currentContext()->functions();
            const auto read = [&](QPoint p) { uchar c[4]{}; gl->glReadPixels(p.x(), m_size.height() - 1 - p.y(), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c); return int(c[1]); };
            const QMutexLocker hold(&lock);
            seen.emplace_back(read(out), read(in));
        }, Qt::DirectConnection);
        for (int n = 0; n < 60; ++n) {
            const qint64 before = feed()->presented();
            feed()->offer(FramePtr(av_frame_clone((n % 2 ? dark : light).get())));
            for (int i = 0; i < 400 && feed()->presented() == before; ++i) QTest::qWait(2);
        }
        disconnect(look);
        const QMutexLocker hold(&lock);
        int late = 0, low = 255, high = 0;
        for (const auto& [o, i] : seen) low = std::min(low, i), high = std::max(high, i);
        for (const auto& [o, i] : seen) if ((o > 40) != (i > (low + high) / 2)) ++late;
        qInfo("%zu frames, glass from %d to %d, %d not of the picture beside it", seen.size(), low, high, late);
        QVERIFY(high > low + 10);
        QCOMPARE(late, 0);
    }
    void question()
    {
        QObject* menu = nullptr;
        each(window->contentItem(), [&](QQuickItem* i) { if (i->property("stoodBack").isValid() && i->property("drops").isValid() + i->metaObject()->indexOfMethod("askEnd()") >= 0) menu = i; });
        QVERIFY(menu);
        QMetaObject::invokeMethod(menu, "askEnd");
        QTest::qWait(3000);
        steady("question", Central);
    }
};

int main(int argc, char** argv)
{
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    qputenv("QSG_ATLAS_SIZE_LIMIT", "0");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QTemporaryDir home;
    for (const char* name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "APPDATA", "LOCALAPPDATA"}) qputenv(name, home.path().toLocal8Bit());
    QCoreApplication::setApplicationName(u"kumori-glass-test"_s);
    QGuiApplication app(argc, argv);
    for (const QString& f : QDir(u":/assets/fonts"_s).entryList({u"*.ttf"_s})) QFontDatabase::addApplicationFont(u":/assets/fonts/"_s + f);
    QGuiApplication::setFont(QFont(u"Kumori Text"_s));
    GlassTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "glass_test.moc"
