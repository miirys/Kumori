// Draws made-up pictures the way the stream is drawn and looks at what comes out. It needs a
// graphics driver, but one that runs on the processor will do.

#include "app/Player.h"
#include "core/Filters.h"
#include "core/Settings.h"
#include "stream/media/PictureFeed.h"
#include "ui/GameMotion.h"
#include "ui/HdrLayer.h"
#include "ui/HdrWindow.h"
#include "ui/InStep.h"
#include "ui/StreamPicture.h"
#include "ui/Rows.h"

#include <QGuiApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <rhi/qrhi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

#ifdef Q_OS_WIN
#include <QSGRendererInterface>
#include <d3d11.h>
#include <timeapi.h>
#include <wrl/client.h>
#endif

using namespace kumori;

// Four quarters: red and green above, blue and white below, in BT.709 with the limited range.
struct Dot {
    int y, u, v;
    QColor seen;
};
static constexpr int Width = 128, Height = 64;
static const Dot& dotAt(int x, int y)
{
    static const Dot dots[] = {{63, 102, 240, QColor(255, 0, 0)}, {173, 42, 26, QColor(0, 255, 0)}, {32, 240, 118, QColor(0, 0, 255)}, {235, 128, 128, QColor(255, 255, 255)}};
    return dots[(y >= Height / 2) * 2 + (x >= Width / 2)];
}

static FramePtr picture(AVPixelFormat format)
{
    FramePtr f(av_frame_alloc());
    f->format = format;
    f->width = Width;
    f->height = Height;
    f->colorspace = AVCOL_SPC_BT709;
    f->color_range = AVCOL_RANGE_MPEG;
    av_frame_get_buffer(f.get(), 0);
    const bool deep = format == AV_PIX_FMT_P010 || format == AV_PIX_FMT_YUV420P10, pairs = format == AV_PIX_FMT_NV12 || format == AV_PIX_FMT_P010;
    const int up = format == AV_PIX_FMT_P010 ? 8 : 2; // where the ten bits lie in their word
    const auto put = [&](int plane, int x, int y, int value) {
        auto* line = f->data[plane] + y * f->linesize[plane];
        if (deep) reinterpret_cast<std::uint16_t*>(line)[x] = std::uint16_t(value << up);
        else line[x] = std::uint8_t(value);
    };
    for (int y = 0; y < Height; ++y) for (int x = 0; x < Width; ++x) put(0, x, y, dotAt(x, y).y);
    for (int y = 0; y < Height / 2; ++y) for (int x = 0; x < Width / 2; ++x) {
        const auto& d = dotAt(x * 2, y * 2);
        put(1, pairs ? x * 2 : x, y, d.u);
        put(pairs ? 1 : 2, pairs ? x * 2 + 1 : x, y, d.v);
    }
    return f;
}

// Any picture, one colour for each dot, in the full range.
static FramePtr painted(QSize size, const std::function<QColor(int, int)>& at)
{
    FramePtr f(av_frame_alloc());
    f->format = AV_PIX_FMT_NV12;
    f->width = size.width();
    f->height = size.height();
    f->colorspace = AVCOL_SPC_BT709;
    f->color_range = AVCOL_RANGE_JPEG;
    f->chroma_location = AVCHROMA_LOC_TOPLEFT;
    av_frame_get_buffer(f.get(), 0);
    for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) {
        const QColor c = at(x, y);
        const double r = c.redF(), g = c.greenF(), b = c.blueF(), l = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        f->data[0][y * f->linesize[0] + x] = std::uint8_t(std::lround(l * 255));
        if (x % 2 || y % 2) continue;
        auto* uv = f->data[1] + y / 2 * f->linesize[1] + x;
        uv[0] = std::uint8_t(std::clamp(std::lround((b - l) / 1.8556 * 255 + 128), 0l, 255l));
        uv[1] = std::uint8_t(std::clamp(std::lround((r - l) / 1.5748 * 255 + 128), 0l, 255l));
    }
    return f;
}

// PQ, both ways: a share of 10000 nits and the signal for it.
static double pqOf(double light)
{
    const double v = std::pow(std::max(light, 0.0), 0.1593017578125);
    return std::pow((0.8359375 + 18.8515625 * v) / (1 + 18.6875 * v), 78.84375);
}

// Bands of one colour each in HDR10, by their signals, in ten bits and the limited range.
using Signal = std::array<double, 3>;
static FramePtr inHdr(QSize size, const std::vector<Signal>& bands)
{
    FramePtr f(av_frame_alloc());
    f->format = AV_PIX_FMT_P010;
    f->width = size.width();
    f->height = size.height();
    f->colorspace = AVCOL_SPC_BT2020_NCL;
    f->color_primaries = AVCOL_PRI_BT2020;
    f->color_trc = AVCOL_TRC_SMPTE2084;
    f->color_range = AVCOL_RANGE_MPEG;
    av_frame_get_buffer(f.get(), 0);
    for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) {
        const auto& [r, g, b] = bands[std::size_t(x) * bands.size() / std::size_t(size.width())];
        const double l = 0.2627 * r + 0.678 * g + 0.0593 * b;
        reinterpret_cast<std::uint16_t*>(f->data[0] + y * f->linesize[0])[x] = std::uint16_t(std::lround(64 + 876 * l) << 6);
        if (x % 2 || y % 2) continue;
        auto* uv = reinterpret_cast<std::uint16_t*>(f->data[1] + y / 2 * f->linesize[1]) + x;
        uv[0] = std::uint16_t(std::lround(512 + 896 * (b - l) / 1.8814) << 6);
        uv[1] = std::uint16_t(std::lround(512 + 896 * (r - l) / 1.4746) << 6);
    }
    return f;
}

// Black, white as other windows have it, what only HDR has, and colours past BT.709.
static constexpr double White = 0.58068888; // 203 nits
static std::vector<Signal> patches() { return {{0, 0, 0}, {0.3, 0.3, 0.3}, {White, White, White}, {0.7518, 0.7518, 0.7518}, {0.6, 0.1, 0.1}, {0.2, 0.65, 0.2}}; }

static double lightOf(QColor c) { return 0.2126 * c.red() + 0.7152 * c.green() + 0.0722 * c.blue(); }

class PictureTest : public QObject {
    Q_OBJECT

    QQuickWindow window;
    StreamPicture item{window.contentItem()};
    Player player{nullptr, nullptr, nullptr};
    Settings settings;
    Filters filters{&settings};

    using Values = std::vector<std::pair<const char*, double>>;
    void use(const char* kind, const Values& values)
    {
        const auto id = QString::fromLatin1(kind);
        filters.remove(id);
        filters.add(id);
        for (const auto& k : filters.kinds()) if (k.toMap()[QStringLiteral("id")] == id) for (const auto& s : k.toMap()[QStringLiteral("sliders")].toList()) filters.set(id, s.toMap()[QStringLiteral("id")].toString(), s.toMap()[QStringLiteral("rest")].toDouble());
        for (const auto& [slider, v] : values) filters.set(id, QString::fromLatin1(slider), v);
    }
    void none() { for (const auto& f : filters.stack()) filters.remove(f.toMap()[QStringLiteral("id")].toString()); }
    QImage look(FramePtr frame)
    {
        const qint64 before = player.feed()->presented();
        player.feed()->offer(std::move(frame));
        for (int i = 0; i < 200 && player.feed()->presented() == before; ++i) QTest::qWait(5);
        return window.grabWindow();
    }
    // The colour in the middle of one of the picture's dots.
    QColor seen(const QImage& image, double x, double y) { return image.pixelColor(int((x + 0.5) * image.width() / Width), int((y + 0.5) * image.height() / Height)); }
    QColor flat(QColor c, const char* kind, const Values& values)
    {
        use(kind, values);
        return seen(look(painted({Width, Height}, [&](int, int) { return c; })), 64, 32);
    }

    void showsQuarters(FramePtr frame)
    {
        player.feed()->reset();
        QTest::qWait(50);
        player.feed()->offer(std::move(frame));
        QTRY_VERIFY(player.feed()->presented() > 0);
        QCOMPARE(player.feed()->refusals(), 0);
        const QImage seen = window.grabWindow();
        QVERIFY(!seen.isNull());
        for (const QPoint at : {QPoint(8, 8), QPoint(56, 24), QPoint(72, 8), QPoint(120, 24), QPoint(8, 40), QPoint(56, 60), QPoint(72, 40), QPoint(126, 62)}) {
            const QColor is = seen.pixelColor(at.x() * seen.width() / Width, at.y() * seen.height() / Height), want = dotAt(at.x(), at.y()).seen;
            const bool close = std::abs(is.red() - want.red()) < 6 && std::abs(is.green() - want.green()) < 6 && std::abs(is.blue() - want.blue()) < 6;
            QVERIFY2(close, qPrintable(QStringLiteral("%1,%2 is %3, not %4").arg(at.x()).arg(at.y()).arg(is.name(), want.name())));
        }
    }

    QString apart(const QImage& image, const std::vector<Signal>& want, double most, double row = 0.5)
    {
        for (std::size_t i = 0; i < want.size(); ++i) {
            const QColor is = image.pixelColor(int((double(i) + 0.5) * image.width() / double(want.size())), int(row * image.height()));
            const Signal got{is.redF(), is.greenF(), is.blueF()};
            for (std::size_t n = 0; n < 3; ++n) if (std::abs(got[n] - want[i][n]) > most) return QStringLiteral("patch %1 is %2 %3 %4, not %5 %6 %7").arg(i).arg(got[0]).arg(got[1]).arg(got[2]).arg(want[i][0]).arg(want[i][1]).arg(want[i][2]);
        }
        return {};
    }
    // The app's own arrangement: the picture and what lies over it, in one layer while both show.
    std::unique_ptr<QQuickItem> around(QQmlEngine& engine)
    {
        qmlRegisterType<HdrLayer>("KumoriTest", 1, 0, "HdrLayer");
        QQmlComponent c(&engine);
        c.setData("import QtQuick; import KumoriTest\n"
                  "Rectangle { property bool mixed: false; property bool laid: false; property alias under: under; color: 'black'\n"
                  "layer.enabled: mixed; layer.format: ShaderEffectSource.RGBA16F; layer.effect: HdrLayer { }\n"
                  "Item { id: under; anchors.fill: parent }\n"
                  "Item { id: over; anchors.fill: parent; visible: parent.mixed || parent.laid; layer.enabled: parent.laid; layer.effect: HdrLayer { }\n"
                  "Row { Repeater { model: ['white', '#808080', 'red', '#80ffffff']; Rectangle { required property color modelData; width: 20; height: 40; color: modelData } } }\n"
                  "ShaderEffectSource { y: 200; width: 240; height: 20; sourceItem: under } } }", {});
        std::unique_ptr<QQuickItem> made(qobject_cast<QQuickItem*>(c.create()));
        if (!made) return qWarning() << c.errors(), nullptr;
        made->setParentItem(window.contentItem());
        made->setSize(window.size());
        return made;
    }

private slots:
    // A copy under glass shows a change in the frame it is made in, and asks for no other one.
    void aCopyIsInStep()
    {
        qmlRegisterType<InStep>("KumoriTest", 1, 0, "InStep");
        QQmlEngine engine;
        QQmlComponent c(&engine);
        c.setData("import QtQuick; import KumoriTest\n"
                  "Item { width: 200; height: 100; property alias ink: under.color; property alias still: still.of\n"
                  "  Rectangle { id: under; width: 100; height: 100; color: 'red' }\n"
                  "  ShaderEffectSource { id: copy; sourceItem: under; visible: false; property InStep step: InStep { id: still } }\n"
                  "  ShaderEffect { x: 100; width: 100; height: 100; property var source: copy } }", {});
        std::unique_ptr<QQuickItem> item(qobject_cast<QQuickItem*>(c.create()));
        QVERIFY2(item, qPrintable(c.errorString()));
        QQuickWindow w;
        w.resize(200, 100);
        item->setParentItem(w.contentItem());
        QQuickItem* copy = item->childItems().at(1);
        QVERIFY(copy->inherits("QQuickShaderEffectSource"));
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QSignalSpy drawn(&w, &QQuickWindow::frameSwapped);
        const auto change = [&](const QColor& to) {
            QTest::qWait(200);
            drawn.clear();
            item->setProperty("ink", to);
            QTest::qWait(300);
            return int(drawn.count());
        };
        QVERIFY(change(Qt::green) >= 2); // what Qt does by itself; without it none of this is needed
        item->setProperty("still", QVariant::fromValue(copy));
        change(Qt::blue);
        QCOMPARE(change(Qt::yellow), 1);
        const QImage seen = w.grabWindow();
        QCOMPARE(seen.pixelColor(150, 50), QColor(Qt::yellow));
        item->setParentItem(nullptr);
    }

    void scrollAtDifferentRefreshRates()
    {
        GameMotion slow, fast;
        for (auto* page : {&slow, &fast}) {
            page->open({}, {}, {});
            page->setScroll(500);
        }
        for (int i = 0; i < 4; ++i) slow.frame(1.0 / 60);
        for (int i = 0; i < 16; ++i) fast.frame(1.0 / 240);
        const auto lower = [](const GameMotion& page) { return page.links().at(GameMotion::Lower).value<ChainLink*>()->dy; };
        QVERIFY(lower(fast) < 500);
        QCOMPARE(lower(slow), lower(fast));
    }

    // The highlight's row is the nearest that may be chosen, by the rule written out here a second time,
    // in any list: rows inside others, folded, hidden, out of use, or in a list with a highlight of its own.
    void theNearestRow()
    {
        qmlRegisterType<Rows>("KumoriTest", 1, 0, "Rows");
        QQmlEngine engine;
        QQmlComponent c(&engine);
        c.setData(R"(import QtQuick; import KumoriTest
Item { id: list; width: 300; height: 600
    property alias watched: rows.watched
    property int moves: 0
    property int seed: 1
    function any(n) { seed = seed * 48271 % 2147483647; return seed % n; }
    Rows { id: rows; of: list; onMoved: ++list.moves }
    Component { id: row; Item { property bool glides: true } }
    Component { id: plain; Item { property bool marks: false } }
    function fill(into, deep) {
        for (let i = 2 + any(4); i > 0; --i) {
            const p = { x: any(40), y: any(500), width: any(200), height: any(90), visible: any(8) > 0, enabled: any(8) > 0, clip: any(3) === 0 };
            const o = deep && any(2) ? plain.createObject(into, p) : row.createObject(into, p);
            if (o.marks === false) { o.marks = any(6) === 0; fill(o, deep - 1); }
            else o.glides = any(6) > 0;
        }
    }
    function clear() { for (const c of Array.from(children)) { c.parent = null; c.destroy(); } }
    function gather(item, x, y, end, out) {
        for (const c of item.children) {
            if (c.glides === false || !c.visible || !c.enabled || c.marks === true) continue;
            const top = y + c.y, bottom = Math.min(end, top + c.height);
            if (c.glides === undefined) gather(c, x + c.x, top, c.clip ? bottom : end, out);
            else if (c.width > 0 && bottom > top) out.push({ row: c, x: x + c.x, y: top, right: x + c.x + c.width, bottom: bottom });
        }
        return out;
    }
    property Item now: null
    function same(times) {
        const places = gather(list, 0, 0, Infinity, []);
        for (; times > 0; --times) {
            const x = any(300), y = any(700) - 50, alone = any(5) === 0;
            let best = null, least = Infinity, above = false, below = false;
            for (const r of places) {
                above = above || r.y <= y;
                below = below || r.bottom > y;
                if (alone && r.row !== now) continue;
                const off = Math.max(0, r.y - y, y - r.bottom + 1) + Math.max(0, r.x - x, x - r.right + 1);
                const far = off <= 0 ? -1 : r.row === now ? Math.max(0, off - 8) : off;
                if (far < least) { least = far; best = r.row; }
            }
            if (rows.nearest(x, y, now, alone) !== best || rows.off !== least || rows.between !== (above && below)) return false;
            if (!alone) now = best;
        }
        return true;
    }
    function push() { for (const c of children) c.y += 1; }
})", {});
        std::unique_ptr<QQuickItem> list(qobject_cast<QQuickItem*>(c.create()));
        QVERIFY2(list, qPrintable(c.errorString()));
        QQuickWindow w;
        w.resize(300, 600);
        list->setParentItem(w.contentItem());
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        list->setProperty("watched", true);
        QVariant same;
        for (int i = 0; i < 200; ++i) {
            QMetaObject::invokeMethod(list.get(), "fill", Q_ARG(QVariant, QVariant::fromValue(list.get())), Q_ARG(QVariant, 3));
            QMetaObject::invokeMethod(list.get(), "same", Q_RETURN_ARG(QVariant, same), Q_ARG(QVariant, 50));
            QVERIFY2(same.toBool(), qPrintable(QString::number(i)));
            QMetaObject::invokeMethod(list.get(), "clear");
        }
        // It is told of rows that moved, once however many they were, and not of a frame in which none did.
        list->setProperty("seed", 5);
        QMetaObject::invokeMethod(list.get(), "fill", Q_ARG(QVariant, QVariant::fromValue(list.get())), Q_ARG(QVariant, 3));
        w.update();
        QTest::qWait(100);
        const int before = list->property("moves").toInt();
        w.update();
        QTest::qWait(100);
        QCOMPARE(list->property("moves").toInt(), before);
        QMetaObject::invokeMethod(list.get(), "push");
        w.update();
        QTest::qWait(100);
        QCOMPARE(list->property("moves").toInt(), before + 1);
        list->setProperty("watched", false);
        QCOMPARE(list->property("moves").toInt(), before + 2);
        list->setParentItem(nullptr);
    }

    void initTestCase()
    {
        window.resize(Width * 4, Height * 4);
        item.setSize(window.size());
        item.setPlayer(&player);
        item.setVisible(false); // as in the app, where it comes into sight with a stream
        item.setVisible(true);
        connect(&window, &QQuickWindow::sceneGraphInitialized, &window, [this] { StreamPicture::describe(&window); }, Qt::DirectConnection);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // The picture's size is only known once one has come.
        player.feed()->offer(picture(AV_PIX_FMT_NV12));
        QTRY_COMPARE(item.streamSize(), QSize(Width, Height));
    }

    void fromMemory_data()
    {
        QTest::addColumn<int>("format");
        QTest::newRow("two planes") << int(AV_PIX_FMT_NV12);
        QTest::newRow("three planes") << int(AV_PIX_FMT_YUV420P);
        QTest::newRow("two planes of ten bits") << int(AV_PIX_FMT_P010);
        QTest::newRow("three planes of ten bits") << int(AV_PIX_FMT_YUV420P10);
    }
    void fromMemory()
    {
        QFETCH(int, format);
        showsQuarters(picture(AVPixelFormat(format)));
    }

    // Neither finer scaling nor crisper dots may change what is flat.
    void treated()
    {
        for (const double crisp : {0.0, 1.0}) for (const bool fine : {false, true}) {
            item.setCrisp(crisp);
            item.setFine(fine);
            showsQuarters(picture(AV_PIX_FMT_NV12));
        }
        item.setCrisp(0);
        item.setFine(false);
    }

    // Colour belongs to the pixels it was taken from: red ends where the grey below it begins.
    void coloursInPlace_data()
    {
        QTest::addColumn<int>("format");
        QTest::newRow("eight bits") << int(AV_PIX_FMT_NV12);
        QTest::newRow("ten bits") << int(AV_PIX_FMT_P010);
    }
    void coloursInPlace()
    {
        QFETCH(int, format);
        FramePtr f = picture(AVPixelFormat(format));
        f->color_range = AVCOL_RANGE_JPEG;
        f->chroma_location = AVCHROMA_LOC_TOPLEFT;
        const bool deep = format == AV_PIX_FMT_P010;
        const auto put = [&](int plane, int x, int y, int value) {
            auto* line = f->data[plane] + y * f->linesize[plane];
            if (deep) reinterpret_cast<std::uint16_t*>(line)[x] = std::uint16_t(value << 8);
            else line[x] = std::uint8_t(value);
        };
        for (int y = 0; y < Height; ++y) for (int x = 0; x < Width; ++x) put(0, x, y, y < 34 ? 54 : 128);
        for (int y = 0; y < Height / 2; ++y) for (int x = 0; x < Width / 2; ++x) {
            put(1, x * 2, y, y * 2 < 34 ? 99 : 128);
            put(1, x * 2 + 1, y, y * 2 < 34 ? 255 : 128);
        }
        player.feed()->reset();
        QTest::qWait(50);
        player.feed()->offer(std::move(f));
        QTRY_VERIFY(player.feed()->presented() > 0);
        const QImage seen = window.grabWindow();
        const auto at = [&](int y) { return seen.pixelColor(64 * seen.width() / Width, (2 * y + 1) * seen.height() / Height / 2); };
        const QColor red = at(32), grey = at(34);
        QVERIFY2(red.red() > 245 && red.green() < 10 && red.blue() < 10, qPrintable(red.name()));
        QVERIFY2(std::abs(grey.red() - grey.green()) < 4 && std::abs(grey.blue() - grey.green()) < 4, qPrintable(grey.name()));
    }

    // The interface does nothing for a quarter of a second, and the stream must not notice.
    void whileTheInterfaceIsBusy()
    {
        showsQuarters(picture(AV_PIX_FMT_NV12));
        const qint64 before = player.feed()->presented();
        std::thread decoder([this] {
            for (int i = 0; i < 12; ++i) {
                player.feed()->offer(picture(AV_PIX_FMT_NV12));
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        });
        decoder.join();
        const qint64 drawn = player.feed()->presented() - before;
        QVERIFY2(drawn >= 8, qPrintable(QStringLiteral("only %1 of 12 were drawn").arg(drawn)));
    }

    // Pictures that come while the window is covered are not dropped ones.
    void coveredWindow()
    {
        using namespace std::chrono_literals;
        PictureFeed feed;
        bool more = false;
        auto now = PictureFeed::Clock::time_point(1h);
        const auto offer = [&](int n) { for (int i = 0; i < n; ++i) feed.offer(picture(AV_PIX_FMT_NV12), {}, now += 8ms); };
        offer(3);
        QVERIFY(feed.take(more, now += 8ms));
        QCOMPARE(feed.dropped(), 2);
        offer(100);
        QVERIFY(!feed.seen(now));
        QVERIFY(feed.take(more, now += 8ms));
        QVERIFY(feed.seen(now));
        QCOMPARE(feed.dropped(), 2);
        offer(2);
        QVERIFY(feed.take(more, now += 8ms));
        QCOMPARE(feed.dropped(), 3);
    }

    // A pair is shown one after the other. Once a picture had to give way the newest goes up at once.
    void behindShowsTheNewest()
    {
        using namespace std::chrono_literals;
        PictureFeed feed;
        feed.setPace(120, 240);
        bool more = false;
        auto now = PictureFeed::Clock::time_point(1h);
        const auto offer = [&](int n) { for (int i = 0; i < n; ++i) feed.offer(picture(AV_PIX_FMT_NV12), {}, now += 8ms); };
        offer(2);
        QVERIFY(feed.take(more, now += 4ms) && more);
        QVERIFY(feed.take(more, now += 4ms) && !more);
        QCOMPARE(feed.dropped(), 0);
        offer(3);
        QVERIFY(feed.take(more, now += 4ms) && !more);
        QCOMPARE(feed.dropped(), 2);
    }

    // A frame of the interface goes out with the next picture where the two rates match, and at once
    // where they do not, where that picture is late, or where one lies there already.
    void aFrameWaitsForItsPicture()
    {
        using namespace std::chrono_literals;
        using Clock = PictureFeed::Clock;
        bool more = false;
        const auto waits = [&](double fps, double hz, Clock::duration ago, bool lies = false, bool away = false) {
            PictureFeed feed;
            feed.setPace(fps, hz);
            const auto step = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / fps));
            const auto now = Clock::now();
            for (int i = 3; i >= 0; --i) {
                feed.offer(picture(AV_PIX_FMT_NV12), {}, now - ago - i * step);
                feed.take(more, now - ago);
                feed.shown();
            }
            if (lies) feed.offer(picture(AV_PIX_FMT_NV12), {}, now);
            if (away) feed.setAway(true, now);
            std::thread decoder([&] {
                std::this_thread::sleep_for(20ms);
                feed.offer(picture(AV_PIX_FMT_NV12));
            });
            const auto from = Clock::now();
            feed.await(from);
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from).count();
            const bool there = bool(feed.take(more));
            decoder.join();
            return std::pair(ms, there);
        };
        auto [ms, there] = waits(25, 25, 0ms);
        QVERIFY2(ms > 10 && ms < 45 && there, qPrintable(QStringLiteral("%1 ms").arg(ms)));
        QVERIFY(waits(25, 60, 0ms).first < 10);              // the display has room for both
        QVERIFY(waits(50, 25, 0ms).first < 10);              // one always lies there soon
        QVERIFY(waits(25, 25, 70ms).first < 10);             // the picture is late, so nothing says when it comes
        QVERIFY(waits(25, 25, 0ms, true).first < 10);
        QVERIFY(waits(25, 25, 0ms, false, true).first < 10); // the player is in another window
        PictureFeed fresh;
        fresh.setPace(25, 25);
        const auto from = Clock::now();
        fresh.await(from);
        QVERIFY(Clock::now() - from < 10ms);
    }

    // Pictures that each wait for the one before are a delay that stays. One is left out, once.
    void aDelayThatStays()
    {
        using namespace std::chrono_literals;
        PictureFeed feed;
        feed.setPace(120, 120);
        const double refresh = 1000 / 120.0;
        const auto step = std::chrono::duration_cast<PictureFeed::Clock::duration>(std::chrono::duration<double, std::milli>(refresh));
        auto now = PictureFeed::Clock::time_point(1h);
        bool more = false;
        // So many pictures, each handed over `waited` after it came. How many the window was given.
        const auto play = [&](int n, double waited, bool other = false) {
            int given = 0;
            for (int i = 0; i < n; ++i) {
                feed.offer(picture(AV_PIX_FMT_NV12), {}, now);
                const bool there = bool(feed.take(more, now));
                given += there;
                if (other && i % 20 == 0) feed.handedOver(false, 0, now);
                if (there) feed.handedOver(true, waited, now + std::chrono::duration_cast<PictureFeed::Clock::duration>(std::chrono::duration<double, std::milli>(waited)));
                now += step;
            }
            return given;
        };
        QCOMPARE(play(400, 0.4), 400);        // on the beat
        QCOMPARE(play(100, 6), 100);          // a burst is over sooner
        QCOMPARE(play(400, 0.4), 400);
        QCOMPARE(play(400, 2.5), 400);        // no room to be had: they would be late again at once
        QCOMPARE(play(400, 6, true), 400);    // frames of the interface in between are the reason
        QCOMPARE(play(130, 6), 129);          // a second of it
        QCOMPARE(feed.dropped(), 1);
        QCOMPARE(std::round(feed.stoodMs()), 6.0);
        QCOMPARE(play(400, 0.4), 400);
        QCOMPARE(play(130, 6), 129);          // back so soon
        QCOMPARE(play(30, 0.4), 30);
        QCOMPARE(play(200, 6), 200);          // so the next one has to wait longer
        QCOMPARE(play(100, 6), 99);
        // Where leaving one out does not help, it is not tried for ever.
        const int given = play(12000, 6);
        QVERIFY2(given >= 11997, qPrintable(QString::number(given)));
    }

    // On a display slower than the stream the picture is looked for as late as the drawing allows.
    void looksLate()
    {
        const double refresh = 1000 / 60.0, room = spareMs(refresh);
        LateLook look;
        int missed = 0;
        const auto play = [&](int n, double drawing) {
            for (int i = 0; i < n; ++i) {
                const double left = refresh - look.at() - drawing;
                missed += left < 0;
                look.handed(std::max(0.0, left), refresh);
            }
            return refresh - look.at() - drawing; // what a frame still waits
        };
        QVERIFY(std::abs(play(300, 1) - room) < 0.2);
        QVERIFY(std::abs(play(300, 3) - room) < 0.2);  // two more milliseconds fit into the room
        QCOMPARE(missed, 0);
        look.handed(1, refresh);                       // a close one
        QVERIFY(refresh - look.at() - 3 > room * 1.9);
        play(12, 3);
        QVERIFY(refresh - look.at() - 3 > room * 1.9); // it does not try again right away
        play(600, 3);
        QVERIFY(std::abs(refresh - look.at() - 3 - room) < 0.4);
        play(20, 20);                                  // too much for this computer: as before
        QCOMPARE(look.at(), 0.0);
        look.handed(100, refresh);                     // nobody sees the window
        QCOMPARE(look.at(), 0.0);
        play(300, 1);
        QVERIFY(look.at() > 0);
        for (int i = 0; i < 4; ++i) look.handed(0, refresh); // the game got slower than the display
        QCOMPARE(look.at(), 0.0);

        PictureFeed feed;
        feed.setPace(120, 60);
        bool more = false;
        auto now = PictureFeed::Clock::now();
        for (int i = 0; i < 100; ++i) {
            feed.offer(picture(AV_PIX_FMT_NV12), {}, now);
            QVERIFY(feed.take(more, now));
            QVERIFY(!feed.handedOver(true, 12, now)); // nothing is left out for it
        }
        feed.handedOver(true, 12, now = PictureFeed::Clock::now());
        feed.await(now);
        QVERIFY(PictureFeed::Clock::now() - now > std::chrono::milliseconds(4));
        feed.await(now);
        QVERIFY(PictureFeed::Clock::now() - now < std::chrono::milliseconds(16));
    }

    // A stream that is over leaves its last picture until it has been out of sight.
    void lastPictureStays()
    {
        showsQuarters(picture(AV_PIX_FMT_NV12));
        const auto corner = [this] { return window.grabWindow().pixelColor(8, 8); };
        const QColor red = corner();
        player.feed()->reset();
        QTest::qWait(50);
        QCOMPARE(corner(), red);
        item.setVisible(false);
        QTest::qWait(50);
        item.setVisible(true);
        QTest::qWait(50);
        QVERIFY(corner() != red);
    }

    // ---- Filters ----

    // The first filter of all has its program ready, so the frame that brings it is like any other.
    void firstUse()
    {
        item.setFilters(&filters);
        std::atomic<qint64> longest = 0;
        QElapsedTimer clock;
        const auto start = connect(&window, &QQuickWindow::beforeSynchronizing, &window, [&] { clock.start(); }, Qt::DirectConnection);
        const auto end = connect(&window, &QQuickWindow::afterRendering, &window, [&] { longest = std::max<qint64>(longest, clock.nsecsElapsed()); }, Qt::DirectConnection);
        const auto took = [&] {
            longest = 0;
            look(picture(AV_PIX_FMT_NV12));
            return double(longest) / 1e6;
        };
        took();
        const double before = took();
        use("details", {{"clarity", 50}, {"bloom", 50}});
        const double first = took(), second = took();
        item.setCorner(20);
        const double corner = took();
        item.setCorner(0);
        disconnect(start);
        disconnect(end);
        none();
        qInfo() << "ms for a frame: before" << before << "first filter" << first << "next" << second << "first corner" << corner;
    }

    // Nothing in use, or nothing that does anything, is the very same picture.
    void nothingInUse()
    {
        const auto scene = [] { return painted({Width, Height}, [](int x, int y) { return QColor((x * 37 + y * 11) % 256, (x * 2) % 256, (y * 53) % 256); }); };
        item.setFilters(nullptr);
        none();
        const QImage plain = look(scene());
        item.setFilters(&filters);
        QCOMPARE(look(scene()), plain);
        for (const auto& k : filters.kinds()) use(k.toMap()[QStringLiteral("id")].toByteArray().constData(), {});
        QCOMPARE(look(scene()), plain);
        use("brightness", {{"gamma", 60}});
        QVERIFY(look(scene()) != plain);
        filters.setBare(true);
        QCOMPARE(look(scene()), plain);
        filters.setBare(false);
        filters.setFilterOn(QStringLiteral("brightness"), false);
        QCOMPARE(look(scene()), plain);
        none();
    }

    // The other program has to come to the same colours when it is asked for next to nothing.
    void sameColours()
    {
        const auto scene = [] { return painted({Width, Height}, [](int x, int y) { return QColor((x * 37 + y * 11) % 256, (x * 2) % 256, (y * 53) % 256); }); };
        item.setFilters(&filters);
        const QImage plain = look(scene());
        use("letterbox", {{"size", 1}});
        const QImage other = look(scene());
        int most = 0;
        for (int y = 40; y < plain.height() - 40; ++y) for (int x = 0; x < plain.width(); ++x) {
            const QColor a = plain.pixelColor(x, y), b = other.pixelColor(x, y);
            most = std::max({most, std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
        }
        none();
        QVERIFY2(most <= 1, qPrintable(QString::number(most)));
    }

    void filtersDoWhatTheySay()
    {
        const QColor grey(110, 110, 110), pale(150, 120, 110), dark(40, 40, 40), light(215, 215, 215), red(200, 40, 40);
        const auto l = [&](QColor c, const char* kind, const Values& v) { return lightOf(flat(c, kind, v)); };
        const auto greyish = [](QColor c, double tolerance) { return std::max({c.red(), c.green(), c.blue()}) - std::min({c.red(), c.green(), c.blue()}) <= tolerance; };

        QVERIFY(l(grey, "brightness", {{"exposure", 100}}) > 140 && l(grey, "brightness", {{"exposure", -100}}) < 80);
        QVERIFY(l(grey, "brightness", {{"gamma", 100}}) > 140 && l(grey, "brightness", {{"gamma", -100}}) < 80);
        QVERIFY(l(dark, "brightness", {{"contrast", 100}}) < 34 && l(light, "brightness", {{"contrast", 100}}) > 224);
        QVERIFY(l(dark, "brightness", {{"contrast", -100}}) > 46 && l(light, "brightness", {{"contrast", -100}}) < 206);
        QVERIFY(l(dark, "brightness", {{"shadows", 100}}) > 65 && l(dark, "brightness", {{"shadows", -100}}) < 20);
        QVERIFY(std::abs(l(light, "brightness", {{"shadows", 100}}) - 215) < 15);
        QVERIFY(l(light, "brightness", {{"highlights", -100}}) < 190 && l(light, "brightness", {{"highlights", 100}}) > 225);
        QVERIFY(std::abs(l(dark, "brightness", {{"highlights", -100}}) - 40) < 10);
        none();

        const QColor vivid = flat(pale, "color", {{"vibrance", 100}}), faded = flat(pale, "color", {{"vibrance", -100}});
        QVERIFY(vivid.red() - vivid.blue() > 60 && greyish(faded, 2));
        QVERIFY(std::abs(lightOf(vivid) - lightOf(pale)) < 6);
        const QColor warm = flat(light, "color", {{"temperature", 100}}), cold = flat(light, "color", {{"temperature", -100}});
        QVERIFY(warm.red() > warm.blue() + 30 && cold.blue() > cold.red() + 30);
        const QColor green = flat(light, "color", {{"tint", 120}, {"tintAmount", 100}}), blue = flat(light, "color", {{"tint", 240}, {"tintAmount", 100}});
        QVERIFY(green.green() > green.red() + 40 && green.green() > green.blue() + 40);
        QVERIFY(blue.blue() > blue.red() + 40 && blue.blue() > blue.green() + 40);
        none();

        const QColor night = flat(light, "night", {{"amount", 100}});
        QVERIFY(night.red() > 200 && night.blue() < 110 && night.green() > night.blue());
        none();
        QVERIFY(greyish(flat(red, "mono", {{"amount", 100}}), 2));
        none();
        for (const char* eye : {"protan", "deutan", "tritan"}) {
            QVERIFY(greyish(flat(grey, "colorblind", {{eye, 100}}), 3));
            QVERIFY(std::abs(l(grey, "colorblind", {{eye, 100}}) - 110) < 3);
        }
        const QColor helped = flat(red, "colorblind", {{"protan", 100}});
        QVERIFY(helped.blue() > 60);
        none();
        const QColor sepia = flat(light, "film", {{"sepia", 100}});
        QVERIFY(sepia.red() > sepia.green() && sepia.green() > sepia.blue() + 15);
        none();

        const auto white = [] { return painted({Width, Height}, [](int, int) { return QColor(230, 230, 230); }); };
        use("vignette", {{"amount", 100}});
        QImage image = look(white());
        QVERIFY(lightOf(seen(image, 64, 32)) > 225 && lightOf(seen(image, 1, 1)) < 60);
        none();
        use("letterbox", {{"size", 100}});
        image = look(white());
        QCOMPARE(seen(image, 64, 2), QColor(0, 0, 0));
        QCOMPARE(seen(image, 64, 14), QColor(0, 0, 0));
        QVERIFY(lightOf(seen(image, 64, 17)) > 225);
        none();
        use("film", {{"grain", 100}});
        image = look(white());
        double least = 255, most = 0;
        for (int x = 100; x < 400; ++x) least = std::min(least, lightOf(image.pixelColor(x, 100))), most = std::max(most, lightOf(image.pixelColor(x, 100)));
        QVERIFY(most - least > 15);
        none();
    }

    // Steps get steeper, faint ones stay as they are, and nothing goes far past what is there.
    void sharpens_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<QByteArray>("slider");
        QTest::newRow("Sharpen") << QByteArray("sharpen") << QByteArray("amount");
        QTest::newRow("Sharpen+") << QByteArray("sharpenPlus") << QByteArray("amount");
        QTest::newRow("Details") << QByteArray("details") << QByteArray("sharpen");
    }
    void sharpens()
    {
        QFETCH(QByteArray, kind);
        QFETCH(QByteArray, slider);
        const auto texture = [](int by) { return painted({Width, Height}, [=](int x, int) { const int v = 120 + (x / 2 % 2 ? by : -by); return QColor(v, v, v); }); };
        const auto edge = [] { return painted({Width, Height}, [](int x, int) { const int v = x < 64 ? 80 : 180; return QColor(v, v, v); }); };
        const auto depth = [&](const QImage& i) { return lightOf(seen(i, 66, 32)) - lightOf(seen(i, 65, 32)); };
        none();
        const double before = depth(look(texture(15))), faint = depth(look(texture(1)));
        use(kind.constData(), {{slider.constData(), 100}});
        const double after = depth(look(texture(15)));
        QVERIFY2(after > before * 1.3, qPrintable(QStringLiteral("%1 to %2").arg(before).arg(after)));
        QVERIFY(std::abs(depth(look(texture(1))) - faint) <= 1);
        const QImage image = look(edge());
        for (int x = 50; x < 78; ++x) QVERIFY2(lightOf(seen(image, x, 32)) > 80 - 14 && lightOf(seen(image, x, 32)) < 180 + 14, qPrintable(QStringLiteral("%1 at %2").arg(lightOf(seen(image, x, 32))).arg(x)));
        none();
    }

    void details()
    {
        // Fine texture on two grounds, the left one dark and the right one light.
        const QSize size(640, 360);
        const auto scene = [&] { return painted(size, [](int x, int y) { const int v = (x < 320 ? 60 : 190) + ((x / 4 + y / 4) % 2 ? 12 : -12); return QColor(v, v, v); }); };
        const auto spread = [&](const QImage& i, double from, double to) {
            double sum = 0, squares = 0;
            int n = 0;
            for (int x = int(from * i.width()); x < int(to * i.width()); ++x) for (int y = i.height() / 3; y < i.height() / 2; ++y, ++n) { const double v = lightOf(i.pixelColor(x, y)); sum += v; squares += v * v; }
            return std::pair{sum / n, std::sqrt(squares / n - sum / n * sum / n)};
        };
        none();
        const auto [darkness, texture] = spread(look(scene()), 0.1, 0.3);
        use("details", {{"clarity", 100}});
        QImage image = look(scene());
        QVERIFY2(spread(image, 0.1, 0.3).second > texture * 1.5, qPrintable(QStringLiteral("%1 from %2").arg(spread(image, 0.1, 0.3).second).arg(texture)));
        // No halo: by the strong edge each side is as light as far from it.
        for (const auto [side, away] : {std::pair{0.47, 0.1}, {0.51, 0.7}}) {
            const double halo = spread(image, side, side + 0.02).first - spread(image, away, away + 0.2).first;
            QVERIFY2(std::abs(halo) < 5, qPrintable(QString::number(halo)));
        }
        use("details", {{"clarity", -100}});
        QVERIFY(spread(look(scene()), 0.1, 0.3).second < texture * 0.6);
        use("details", {{"toning", 100}});
        image = look(scene());
        QVERIFY(spread(image, 0.1, 0.3).first > darkness + 4 && spread(image, 0.7, 0.9).first < 186);
        use("details", {{"toning", -100}});
        QVERIFY(spread(look(scene()), 0.1, 0.3).first < darkness - 4);
        none();

        // A lamp on black lights what is around it, a little less further out, and upright.
        const auto lamp = [&] { return painted(size, [](int x, int y) { return std::hypot(x - 200, y - 90) < 24 ? QColor(255, 200, 120) : QColor(20, 20, 20); }); };
        use("details", {{"bloom", 100}});
        image = look(lamp());
        const auto at = [&](int x, int y) { return image.pixelColor(x * image.width() / size.width(), y * image.height() / size.height()); };
        QVERIFY2(lightOf(at(230, 90)) > lightOf(at(270, 90)) + 4 && lightOf(at(270, 90)) > lightOf(at(600, 90)), qPrintable(at(230, 90).name() + at(270, 90).name() + at(600, 90).name()));
        QVERIFY(at(230, 90).red() > at(230, 90).blue());
        QVERIFY(std::abs(lightOf(at(600, 270)) - 20) < 3 && std::abs(lightOf(at(200, 270)) - 20) < 3);
        none();

        const auto lines = [&] { return painted(size, [](int, int y) { return y / 2 % 2 ? QColor(200, 200, 200) : QColor(50, 50, 50); }); };
        use("tilt", {{"blur", 100}, {"area", 20}});
        image = look(lines());
        const auto depth = [&](double from, double to) { double least = 255, most = 0; for (int y = int(from * image.height()); y < int(to * image.height()); ++y) { const double v = lightOf(image.pixelColor(image.width() / 2, y)); least = std::min(least, v), most = std::max(most, v); } return most - least; };
        QVERIFY2(depth(0.48, 0.52) > 100 && depth(0.02, 0.08) < 12 && depth(0.92, 0.98) < 12, qPrintable(QStringLiteral("%1 %2 %3").arg(depth(0.48, 0.52)).arg(depth(0.02, 0.08)).arg(depth(0.92, 0.98))));
        none();
        showsQuarters(picture(AV_PIX_FMT_NV12));
    }

    // Whatever is asked for, black stays black, white is not left out, and greys are grey.
    void blackStaysBlack()
    {
        const auto scene = [] { return painted({Width, Height}, [](int x, int) { return x < 64 ? QColor(0, 0, 0) : QColor(255, 255, 255); }); };
        for (const auto& k : filters.kinds()) {
            const auto kind = k.toMap();
            const QByteArray id = kind[QStringLiteral("id")].toByteArray();
            for (const auto& s : kind[QStringLiteral("sliders")].toList()) for (const char* end : {"from", "to"}) {
                const QByteArray slider = s.toMap()[QStringLiteral("id")].toByteArray();
                use(id.constData(), {});
                filters.reset(QString::fromLatin1(id));
                filters.set(QString::fromLatin1(id), QString::fromLatin1(slider), s.toMap()[QString::fromLatin1(end)].toDouble());
                if (id == "tilt" || slider == "bloom") continue; // light spills, as it should
                const QImage image = look(scene());
                for (const int x : {2, 30, 61}) QVERIFY2(lightOf(seen(image, x, 32)) == 0, qPrintable(QStringLiteral("%1 %2 %3: %4 at %5").arg(QString::fromLatin1(id), QString::fromLatin1(slider), QString::fromLatin1(end), seen(image, x, 32).name()).arg(x)));
                if (id == "brightness") QVERIFY(lightOf(seen(image, 120, 32)) > (slider == "exposure" && *end == 'f' ? 125 : 250));
                if (id == "brightness" || id == "sharpen" || id == "details") QVERIFY(seen(image, 120, 32).red() == seen(image, 120, 32).blue());
            }
            none();
        }
    }

    // Dark steps pulled apart by a filter must not turn into bands.
    void noBands()
    {
        const QSize size(1024, 512);
        const auto scene = [&] { return painted(size, [](int x, int) { const int v = 8 + x / 64; return QColor(v, v, v); }); };
        use("brightness", {{"shadows", 100}, {"exposure", 100}, {"gamma", 100}});
        const QImage image = look(scene());
        double before = -1, jump = 0;
        for (int from = 0; from + 32 <= image.width(); from += 32) {
            double sum = 0;
            for (int x = from; x < from + 32; ++x) for (int y = 0; y < image.height(); y += 2) sum += lightOf(image.pixelColor(x, y));
            sum /= 32 * (image.height() / 2);
            if (before >= 0) jump = std::max(jump, sum - before);
            before = sum;
        }
        // Each step is four or so levels high, and the noise in it as wide.
        double least = 255, most = 0;
        for (int x = 40; x < 60; ++x) for (int y = 0; y < 100; ++y) least = std::min(least, lightOf(image.pixelColor(x, y))), most = std::max(most, lightOf(image.pixelColor(x, y)));
        qInfo() << "a step" << jump << "its noise" << most - least;
        QVERIFY(most - least >= jump * 0.7);
        none();
    }

    void corners()
    {
        const auto white = [] { return painted({Width, Height}, [](int, int) { return QColor(255, 255, 255); }); };
        window.setColor(Qt::black);
        item.setCorner(40);
        for (const double scale : {1.0, 0.7}) {
            item.setTransformOrigin(QQuickItem::TopLeft);
            item.setScale(scale);
            const QImage image = look(white());
            const double ratio = double(image.width()) / window.width() * scale;
            const auto at = [&](double x, double y) { return lightOf(image.pixelColor(int(x * ratio), int(y * ratio))); };
            QCOMPARE(at(2, 2), 0);
            QCOMPARE(at(8, 8), 0);
            QVERIFY(at(16, 16) > 250 && at(256, 4) > 250 && at(4, 128) > 250);
            QCOMPARE(at(510, 2), 0);
            QCOMPARE(at(2, 254), 0);
            int between = 0; // along the round part there are dots that are partly covered
            for (int y = 0; y < int(40 * ratio); ++y) for (int x = 0; x < int(40 * ratio); ++x) { const double v = lightOf(image.pixelColor(x, y)); between += v > 20 && v < 235; }
            QVERIFY2(between > 15 && between < 200, qPrintable(QString::number(between)));
        }
        item.setScale(1);
        item.setCorner(0);
        window.setColor(Qt::white);
        showsQuarters(picture(AV_PIX_FMT_NV12));
    }

    // Filters come and go while pictures do, and each picture is still drawn. The next one waits for
    // it, as a computer without a graphics chip takes longer over a filter than a picture lasts.
    void changesInFlight()
    {
        showsQuarters(picture(AV_PIX_FMT_NV12));
        const qint64 before = player.feed()->presented(), lost = player.feed()->dropped();
        for (int i = 0; i < 60; ++i) {
            if (i % 5 == 0) use("details", {{"clarity", i % 2 ? 80 : 0}});
            if (i % 7 == 0) item.setCorner(i % 2 ? 12 : 0);
            player.feed()->offer(picture(AV_PIX_FMT_NV12));
            QTest::qWait(16);
            QTRY_VERIFY_WITH_TIMEOUT(player.feed()->presented() - before > i, 1000);
        }
        item.setCorner(0);
        none();
        QVERIFY2(player.feed()->presented() - before == 60 && player.feed()->dropped() == lost, qPrintable(QStringLiteral("%1 drawn, %2 dropped").arg(player.feed()->presented() - before).arg(player.feed()->dropped() - lost)));
        showsQuarters(picture(AV_PIX_FMT_NV12));
    }

    // Between two pictures too, a change is on the screen without waiting for the next one.
    void changesAtOnce()
    {
        look(picture(AV_PIX_FMT_NV12));
        QTest::qWait(100);
        QSignalSpy drawn(&window, &QQuickWindow::frameSwapped);
        item.setClose(false);
        QTRY_VERIFY_WITH_TIMEOUT(drawn.count() > 0, 1000);
        QTest::qWait(100);
        drawn.clear();
        item.setClose(true);
        QTRY_VERIFY_WITH_TIMEOUT(drawn.count() > 0, 1000);
    }

    // ---- HDR ----

    void hdr()
    {
        none();
        item.setFilters(nullptr);
        QQmlEngine engine;
        const auto all = around(engine);
        QVERIFY(all);
        auto* hdr = new HdrWindow(&window);
        auto* under = all->property("under").value<QQuickItem*>();
        item.setParentItem(under);
        const auto back = qScopeGuard([&] {
            item.setParentItem(window.contentItem());
            item.setHdr(false);
            player.feed()->reset();
            QTest::qWait(50);
            delete hdr;
            item.setVisible(false);
            QTest::qWait(50);
            item.setVisible(true);
        });
        player.feed()->reset();
        QTest::qWait(50);
        const double step = 1.0 / 255, slack = 1.6 * step; // what is read back has eight bits
        const auto frame = [&] { return inHdr({Width * 3, Height * 3}, patches()); };
        enum { Alone, Laid, Mixed };
        const auto set = [&](int how) { all->setProperty("mixed", how == Mixed); all->setProperty("laid", how == Laid); };
        const double light = [] { const double v = std::pow(0.3, 1 / 78.84375); return std::pow((v - 0.8359375) / (18.8515625 - 18.6875 * v), 1 / 0.1593017578125); }();
        const double grey = std::pow(10000.0 / 203 * light, 1 / 2.2);
        const auto greys = [](const QImage& i) { return i.copy(0, 0, i.width() * 4 / 6, i.height()); };

        // A window that cannot be in HDR shows it as others would be: white is white, what is brighter too.
        look(frame());
        QImage image = look(frame());
        QCOMPARE(apart(greys(image), {{0, 0, 0}, {grey, grey, grey}, {1, 1, 1}, {1, 1, 1}}, 2.5 / 255), QString());
        QVERIFY(!hdr->on());
#ifndef Q_OS_LINUX
        QSKIP("no window is in HDR here yet");
#endif

        // Alone in a window in HDR it goes out as it came.
        hdr->pretend();
        item.setHdr(true);
        image = look(frame());
        QVERIFY(hdr->on());
        QCOMPARE(apart(image, patches(), slack), QString());

        // What lies over it comes out as bright as in any other window, whether it is brought into
        // HDR by itself or with the picture. A copy of the picture, as under glass, has no more than white.
        const double ratio = double(image.width()) / window.width(), mid = pqOf(std::pow(128 / 255.0, 2.2) * 203 / 10000);
        const Signal red{pqOf(0.627404 * 0.0203), pqOf(0.069097 * 0.0203), pqOf(0.016391 * 0.0203)};
        for (const int how : {Laid, Mixed}) {
            set(how);
            image = look(frame());
            QVERIFY(hdr->on());
            QCOMPARE(apart(image, patches(), how == Laid ? slack : 3 * step), QString());
            const auto over = [&](int n, const Signal& want) { return apart(image.copy(int((20 * n + 5) * ratio), int(10 * ratio), 4, 4), {want}, 2 * step); };
            QCOMPARE(over(0, {White, White, White}), QString());
            QCOMPARE(over(1, {mid, mid, mid}), QString());
            QCOMPARE(over(2, red), QString());
            const double half = how == Laid ? White * 128 / 255 : mid; // over black
            QCOMPARE(over(3, {half, half, half}), QString());
            QCOMPARE(apart(greys(image.copy(0, int(205 * ratio), int(240 * ratio), int(10 * ratio))), {{0, 0, 0}, {0.3, 0.3, 0.3}, {White, White, White}, {White, White, White}}, 0.012), QString());
        }

        // The next picture is not in HDR, and neither is the window from that very frame on.
        std::array<QImage, 3> plain;
        for (const int how : {Mixed, Laid, Alone}) {
            set(how);
            look(frame());
            QVERIFY(hdr->on());
            plain[std::size_t(how)] = look(picture(AV_PIX_FMT_P010));
            QVERIFY(!hdr->on());
            if (how != Alone) QCOMPARE(plain[std::size_t(how)].pixelColor(int(5 * ratio), int(10 * ratio)), QColor(Qt::white));
        }
        for (const QPoint at : {QPoint(56, 24), QPoint(72, 24), QPoint(8, 40), QPoint(72, 40)}) for (const int how : {Laid, Mixed}) {
            const QColor a = seen(plain[Alone], at.x(), at.y()), b = seen(plain[std::size_t(how)], at.x(), at.y());
            QVERIFY(std::abs(a.redF() - b.redF()) < 1.5 / 255 && std::abs(a.greenF() - b.greenF()) < 1.5 / 255 && std::abs(a.blueF() - b.blueF()) < 1.5 / 255);
        }

        // Filters are applied to the picture as it came, and the way out is the same.
        item.setFilters(&filters);
        use("letterbox", {{"size", 1}});
        QCOMPARE(apart(look(frame()), patches(), slack + step), QString());
        set(Mixed);
        QCOMPARE(apart(look(frame()), patches(), 3 * step + slack), QString());
        none();
        set(Alone);
    }

    // COST=1: the graphics card's own time for a frame at 1440p, alone and with something over it.
    void hdrCost()
    {
        if (!qEnvironmentVariableIsSet("COST")) QSKIP("only when asked");
        none();
        const QSize size(2560, 1440), before = window.size();
        window.resize(size);
        QTest::qWait(300);
        QQmlEngine engine;
        const auto all = around(engine);
        QVERIFY(all);
        all->setSize(size);
        auto* hdr = new HdrWindow(&window);
        item.setParentItem(all->property("under").value<QQuickItem*>());
        item.setSize(size);
        player.feed()->reset();
        QTest::qWait(50);
        hdr->pretend();
        item.setHdr(true);
        const FramePtr bright = inHdr(size, patches()), plain = painted(size, [](int x, int y) { return QColor(x % 256, y % 256, 90); });
        std::mutex lock;
        std::vector<double> times;
        std::atomic<int> drawn = 0;
        const auto ends = connect(&window, &QQuickWindow::afterRendering, &window, [&] {
            ++drawn;
            const double t = window.swapChain()->currentFrameCommandBuffer()->lastCompletedGpuTime() * 1000;
            const std::lock_guard hold(lock);
            if (t > 0) times.push_back(t);
        }, Qt::DirectConnection);
        for (int turn = 0; turn < 3; ++turn) for (const auto& [name, frame, how] : {std::tuple{"sdr", &plain, ""}, {"hdr alone", &bright, ""}, {"hdr with something over it", &bright, "laid"}, {"hdr as one", &bright, "mixed"}}) {
            for (const char* one : {"laid", "mixed"}) all->setProperty(one, std::string_view(how) == one);
            look(FramePtr(av_frame_clone(frame->get())));
            QElapsedTimer clock;
            clock.start();
            const int from = drawn;
            for (int i = 0; i < 400; ++i) {
                if (i == 50) { const std::lock_guard hold(lock); times.clear(); }
                // As the render thread does it for each picture of a stream.
                const int last = drawn;
                item.update();
                for (int n = 0; n < 50 && drawn == last; ++n) QTest::qWait(1);
            }
            const std::lock_guard hold(lock);
            std::ranges::sort(times);
            qInfo() << name << "ms" << (times.empty() ? -1 : times[times.size() / 2]) << "frames a second" << (drawn - from) * 1000.0 / double(clock.elapsed());
        }
        disconnect(ends);
        item.setParentItem(window.contentItem());
        item.setHdr(false);
        window.resize(before);
        item.setSize(before);
        player.feed()->reset();
        QTest::qWait(50);
        delete hdr;
    }

    // SHOW=folder draws the pictures in it with each filter, for looking at.
    void shown()
    {
        const QString folder = qEnvironmentVariable("SHOW");
        if (folder.isEmpty()) QSKIP("only for looking at");
        item.setFilters(&filters);
        const QDir dir(folder);
        const QString only = qEnvironmentVariable("ONLY");
        for (const auto& file : dir.entryList({QStringLiteral("in-*")}, QDir::Files)) {
            const QImage image(dir.filePath(file));
            const QSize size(image.width() / 2 * 2, image.height() / 2 * 2);
            window.resize(size);
            item.setSize(size);
            const auto draw = [&](const QString& name) {
                look(painted(size, [&](int x, int y) { return image.pixelColor(x, y); }));
                look(painted(size, [&](int x, int y) { return image.pixelColor(x, y); })).save(dir.filePath(QStringLiteral("out-%1-%2.png").arg(file.section(u'-', 1).section(u'.', 0, 0), name)));
            };
            QTest::qWait(200);
            none();
            draw(QStringLiteral("none"));
            for (const auto& k : filters.kinds()) for (const auto& s : k.toMap()[QStringLiteral("sliders")].toList()) for (const QString& end : {QStringLiteral("from"), QStringLiteral("to")}) {
                const QByteArray id = k.toMap()[QStringLiteral("id")].toByteArray(), slider = s.toMap()[QStringLiteral("id")].toByteArray();
                if (s.toMap()[end] == s.toMap()[QStringLiteral("rest")] || (!only.isEmpty() && !only.contains(QString::fromLatin1(id)))) continue;
                use(id.constData(), {{slider.constData(), s.toMap()[end].toDouble()}});
                if (slider == "size" || slider == "area" || slider == "place" || slider == "tint") filters.reset(QString::fromLatin1(id)), filters.set(QString::fromLatin1(id), QString::fromLatin1(slider), s.toMap()[end].toDouble());
                if (slider == "tint") filters.set(QString::fromLatin1(id), QStringLiteral("tintAmount"), 100);
                draw(QString::fromLatin1(id + "-" + slider + "-") + end);
                none();
            }
            item.setCorner(24);
            item.setScale(0.7);
            draw(QStringLiteral("corner"));
            item.setCorner(0);
            item.setScale(1);
        }
    }

    // COST=1 measures what each filter takes of the graphics card at 1440p, by its own clock
    // (QSG_RHI_PROFILE=1). Six pictures at once, or the chip never leaves its lowest speed.
    void cost()
    {
        if (!qEnvironmentVariableIsSet("COST")) QSKIP("only when asked");
        const QSize size(2560, 1440);
        window.resize(size);
        constexpr int Count = 6;
        item.setVisible(false);
        std::vector<std::unique_ptr<Player>> players;
        std::vector<std::unique_ptr<StreamPicture>> items;
        for (int i = 0; i < Count; ++i) {
            players.push_back(std::make_unique<Player>(nullptr, nullptr, nullptr));
            auto& one = items.emplace_back(std::make_unique<StreamPicture>(window.contentItem()));
            one->setSize(size);
            one->setOpacity(0.99); // so that those on top do not cover the others
            one->setFilters(&filters);
            one->setPlayer(players.back().get());
        }
        std::vector<FramePtr> scenes;
        for (int n = 0; n < 4; ++n) scenes.push_back(painted(size, [n](int x, int y) { const int v = ((x * 7 + n * 31) ^ (y * 13)) & 255; return QColor(v, (x + n * 9) / 11 % 256, (y + v) % 256); }));
        std::mutex lock;
        std::vector<double> times;
        std::atomic<int> drawn = 0;
        connect(&window, &QQuickWindow::afterRendering, &window, [&] {
            ++drawn;
            const double t = window.swapChain()->currentFrameCommandBuffer()->lastCompletedGpuTime() * 1000;
            const std::lock_guard hold(lock);
            if (t > 0) times.push_back(t / Count);
        }, Qt::DirectConnection);
        struct Case { const char* name; std::vector<std::pair<const char*, Values>> filters; double corner = 0, scale = 1; };
        std::vector<Case> cases{{"none", {}}, {"none, colour not close", {}}, {"sharpen", {{"sharpen", {{"amount", 100}}}}}, {"sharpen+", {{"sharpenPlus", {{"amount", 100}, {"texture", 100}}}}}, {"clarity and toning", {{"details", {{"clarity", 100}, {"toning", 50}}}}}, {"bloom", {{"details", {{"bloom", 100}}}}}, {"brightness", {{"brightness", {{"shadows", 50}, {"gamma", 20}}}}}, {"color", {{"color", {{"vibrance", 50}, {"temperature", 30}}}}}, {"vignette", {{"vignette", {{"amount", 50}}}}}, {"tilt", {{"tilt", {{"blur", 100}, {"area", 30}}}}}, {"film", {{"film", {{"grain", 50}, {"sepia", 50}}}}}, {"corner", {}, 24, 1}, {"corner at 0.7", {}, 24, 0.7}};
        Case all{"everything", {}};
        for (std::size_t i = 2; i < cases.size(); ++i) for (const auto& f : cases[i].filters) if (std::string_view(f.first) != "details") all.filters.push_back(f);
        all.filters.push_back({"details", {{"sharpen", 100}, {"clarity", 100}, {"toning", 50}, {"bloom", 50}}});
        for (const char* one : {"night", "mono"}) all.filters.push_back({one, {{"amount", 50}}});
        all.filters.push_back({"colorblind", {{"deutan", 100}}});
        all.filters.push_back({"letterbox", {{"size", 20}}});
        cases.push_back(all);
        all.name = "everything but Tilt-Shift";
        std::erase_if(all.filters, [](const auto& f) { return std::string_view(f.first) == "tilt"; });
        cases.push_back(all);
        std::map<const char*, std::vector<double>> found;
        for (int turn = 0; turn < 3; ++turn) for (const auto& c : cases) {
            none();
            for (const auto& [kind, values] : c.filters) use(kind, values);
            for (auto& one : items) one->setCorner(c.corner), one->setScale(c.scale), one->setClose(std::string_view(c.name) != "none, colour not close");
            // A new picture only now and then, so that copying it up does not hide the rest. The
            // small copies are made only then, and INTEL_MEASURE=draw,file=... shows what they take.
            for (int i = 0; i < 64; ++i) {
                if (i == 12) { const std::lock_guard hold(lock); times.clear(); }
                if (i % 8 == 0) for (auto& p : players) p->feed()->offer(FramePtr(av_frame_clone(scenes[std::size_t(i / 8) % 4].get())));
                const int before = drawn;
                window.update();
                for (int n = 0; n < 50 && drawn == before; ++n) QTest::qWait(1);
            }
            const std::lock_guard hold(lock);
            std::ranges::sort(times);
            if (!times.empty()) found[c.name].push_back(times[times.size() / 2]);
        }
        for (const auto& c : cases) {
            QString line;
            for (const double t : found[c.name]) line += QStringLiteral(" %1").arg(t, 0, 'f', 3);
            const auto low = [&](const char* name) { return found[name].empty() ? 0 : std::ranges::min(found[name]); };
            line += QStringLiteral("  +%1").arg(low(c.name) - low("none"), 0, 'f', 3);
            qInfo().noquote() << QString::fromLatin1(c.name).leftJustified(26) << line;
        }
        none();
        item.setVisible(true);
    }

#ifdef Q_OS_WIN
    // As a decoder leaves them: one layer of many in one texture, a little larger than the picture.
    void fromTheCard_data()
    {
        QTest::addColumn<bool>("inPlace");
        QTest::newRow("copied") << false;
        QTest::newRow("in place") << true;
    }
    void fromTheCard()
    {
        QFETCH(bool, inPlace);
        using Microsoft::WRL::ComPtr;
        auto* device = static_cast<ID3D11Device*>(window.rendererInterface()->getResource(&window, QSGRendererInterface::DeviceResource));
        QVERIFY(device);
        UINT takes = 0;
        if (FAILED(device->CheckFormatSupport(DXGI_FORMAT_NV12, &takes)) || !(takes & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE)) QSKIP("this driver has no NV12");
        constexpr int more = 16;
        D3D11_TEXTURE2D_DESC want{};
        want.Width = Width + more;
        want.Height = Height + more;
        want.MipLevels = 1;
        want.ArraySize = 4;
        want.Format = DXGI_FORMAT_NV12;
        want.SampleDesc.Count = 1;
        want.BindFlags = inPlace ? D3D11_BIND_SHADER_RESOURCE : D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> texture;
        HRESULT made = device->CreateTexture2D(&want, nullptr, &texture);
        if (FAILED(made)) {
            // Windows' own driver makes no layers of video. One alone is still drawn the same way.
            want.ArraySize = 1;
            made = device->CreateTexture2D(&want, nullptr, &texture);
        }
        if (FAILED(made)) QSKIP(qPrintable(QStringLiteral("this driver makes no such texture: %1").arg(quint32(made), 8, 16)));

        const UINT layers = want.ArraySize, shown = layers / 2;
        qInfo() << "layers" << layers;

        // Video formats are filled by way of a texture the processor can write to.
        want.ArraySize = 1;
        want.BindFlags = 0;
        want.Usage = D3D11_USAGE_STAGING;
        want.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ComPtr<ID3D11Texture2D> desk;
        QCOMPARE(device->CreateTexture2D(&want, nullptr, &desk), S_OK);
        ComPtr<ID3D11DeviceContext> context;
        device->GetImmediateContext(&context);
        const FramePtr from = picture(AV_PIX_FMT_NV12);
        for (UINT layer = 0; layer < layers; ++layer) {
            D3D11_MAPPED_SUBRESOURCE to{};
            QCOMPARE(context->Map(desk.Get(), 0, D3D11_MAP_WRITE, 0, &to), S_OK);
            auto* dots = static_cast<std::uint8_t*>(to.pData);
            // Grey everywhere but in the layer to be shown, and around the picture there.
            std::memset(dots, 128, std::size_t(to.RowPitch) * (Height + more) * 3 / 2);
            if (layer == shown) {
                for (int y = 0; y < Height; ++y) std::memcpy(dots + std::size_t(y) * to.RowPitch, from->data[0] + y * from->linesize[0], Width);
                for (int y = 0; y < Height / 2; ++y) std::memcpy(dots + std::size_t(Height + more + y) * to.RowPitch, from->data[1] + y * from->linesize[1], Width);
            }
            context->Unmap(desk.Get(), 0);
            context->CopySubresourceRegion(texture.Get(), layer, 0, 0, 0, desk.Get(), 0, nullptr);
        }
        FramePtr f(av_frame_alloc());
        f->format = AV_PIX_FMT_D3D11;
        f->width = Width;
        f->height = Height;
        f->colorspace = AVCOL_SPC_BT709;
        f->color_range = AVCOL_RANGE_MPEG;
        f->data[0] = reinterpret_cast<std::uint8_t*>(texture.Get());
        f->data[1] = reinterpret_cast<std::uint8_t*>(std::intptr_t(shown));
        showsQuarters(std::move(f));
        player.feed()->reset();
        QTest::qWait(50);
    }
#endif
};

int main(int argc, char** argv)
{
#ifdef Q_OS_WIN
    qputenv("QT_D3D_NO_VBLANK_THREAD", "1"); // as the app does
    timeBeginPeriod(1); // as Awake does for a stream, or every wait here is cut into slices of 15 ms
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#else
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QGuiApplication app(argc, argv);
    QTemporaryDir home; // not what the player has kept
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, home.path());
    PictureTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "picture_test.moc"
