// Draws made-up pictures the way the stream is drawn and looks at what comes out. It needs a
// graphics driver, but one that runs on the processor will do.

#include "app/Player.h"
#include "stream/media/PictureFeed.h"
#include "ui/GameMotion.h"
#include "ui/StreamPicture.h"

#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTest>

#include <chrono>
#include <thread>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

#ifdef Q_OS_WIN
#include <QSGRendererInterface>
#include <d3d11.h>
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

class PictureTest : public QObject {
    Q_OBJECT

    QQuickWindow window;
    StreamPicture item{window.contentItem()};
    Player player{nullptr, nullptr, nullptr};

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

private slots:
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

    void initTestCase()
    {
        window.resize(Width * 4, Height * 4);
        item.setSize(window.size());
        item.setPlayer(&player);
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
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
#else
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QGuiApplication app(argc, argv);
    PictureTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "picture_test.moc"
