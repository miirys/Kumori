#include "ui/Images.h"

#include <QCoreApplication>
#include <QImageReader>
#include <QLinearGradient>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QQmlEngine>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>

#include <qrencode.h>

#include <cmath>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

QNetworkAccessManager* cached(QObject* parent, const QString& folder, qint64 bytes)
{
    auto* m = new QNetworkAccessManager(parent);
    auto* disk = new QNetworkDiskCache(m);
    disk->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u'/' + folder);
    disk->setMaximumCacheSize(bytes);
    m->setCache(disk);
    m->setTransferTimeout(20000);
    return m;
}

QNetworkRequest ask(const QUrl& url)
{
    QNetworkRequest r(url);
    // Art never changes under one address, so what is on disk is good.
    r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    return r;
}

class CachingManager final : public QNetworkAccessManager {
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& r, QIODevice* body) override
    {
        QNetworkRequest kept(r);
        kept.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        return QNetworkAccessManager::createRequest(op, kept, body);
    }
};

class Factory final : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager* create(QObject* parent) override
    {
        auto* m = new CachingManager(parent);
        auto* disk = new QNetworkDiskCache(m);
        disk->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/art"_s);
        disk->setMaximumCacheSize(400ll * 1024 * 1024);
        m->setCache(disk);
        m->setTransferTimeout(20000);
        return m;
    }
};

// ---- Made-up art ----

QImage drawArt(const QString& id, QSize asked)
{
    const bool tall = id.startsWith(u"tall");
    const int seed = id.section(u'/', -1).toInt();
    QSize size = tall ? QSize(600, 900) : QSize(1920, 1080);
    if (asked.width() > 0 && asked.width() < size.width()) size = QSize(asked.width(), asked.width() * size.height() / size.width());
    QRandomGenerator random(quint32(seed * 7919 + 13));
    const double hue = std::fmod(seed * 0.1537 + 0.55, 1.0);
    const auto colour = [&](double shift, double s, double v) { return QColor::fromHsvF(float(std::fmod(hue + shift + 1, 1.0)), float(s), float(v)); };
    QImage out(size, QImage::Format_RGB32);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    const double w = size.width(), h = size.height();
    QLinearGradient sky(0, 0, 0, h);
    sky.setColorAt(0, colour(0.08, 0.7, 0.22));
    sky.setColorAt(0.55, colour(0, 0.62, 0.62));
    sky.setColorAt(1, colour(-0.08, 0.5, 0.95));
    p.fillRect(QRectF(0, 0, w, h), sky);
    const QPointF sun(w * (0.55 + 0.3 * random.generateDouble()), h * (0.28 + 0.2 * random.generateDouble()));
    QRadialGradient light(sun, w * 0.45);
    light.setColorAt(0, QColor(255, 244, 220, 230));
    light.setColorAt(0.12, QColor(255, 236, 200, 150));
    light.setColorAt(1, QColor(255, 236, 200, 0));
    p.fillRect(QRectF(0, 0, w, h), light);
    for (int layer = 0; layer < 5; ++layer) {
        const double base = h * (0.5 + 0.11 * layer), tallness = h * (0.2 - 0.025 * layer);
        QPainterPath hill;
        hill.moveTo(0, h);
        const double a = random.generateDouble() * 6, b = random.generateDouble() * 6;
        for (int i = 0; i <= 96; ++i) {
            const double t = i / 96.0;
            const double y = std::sin(t * 5 + a) * 0.5 + std::sin(t * 13 + b) * 0.25 + std::sin(t * 31 + a * b) * 0.09;
            hill.lineTo(t * w, base - y * tallness);
        }
        hill.lineTo(w, h);
        p.fillPath(hill, colour(0.03 * layer, 0.6, 0.5 - 0.095 * layer));
    }
    return out;
}

// ---- The background's frosted art ----

void blurLine(const float* in, float* out, int n, int step, int radius)
{
    const float weight = 1.f / float(2 * radius + 1);
    float sum = 0;
    const auto at = [&](int i) { return in[std::clamp(i, 0, n - 1) * step]; };
    for (int i = -radius; i <= radius; ++i) sum += at(i);
    for (int i = 0; i < n; ++i) {
        out[i * step] = sum * weight;
        sum += at(i + radius + 1) - at(i - radius);
    }
}

QImage frost(const QImage& picture)
{
    constexpr int w = 480, h = 270;
    const QImage scaled = picture.scaled(w, h, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const QImage small = scaled.copy((scaled.width() - w) / 2, (scaled.height() - h) / 2, w, h).convertToFormat(QImage::Format_RGB32);
    std::array<std::vector<float>, 3> planes;
    std::vector<float> other(w * h);
    for (int c = 0; c < 3; ++c) {
        auto& plane = planes[std::size_t(c)];
        plane.resize(w * h);
        for (int y = 0; y < h; ++y) {
            const QRgb* line = reinterpret_cast<const QRgb*>(small.constScanLine(y));
            for (int x = 0; x < w; ++x) plane[std::size_t(y * w + x)] = float((line[x] >> (16 - 8 * c)) & 0xff);
        }
        // Three passes of a box are a Gaussian for the eye: radius 14 here.
        for (int pass = 0; pass < 3; ++pass) {
            for (int y = 0; y < h; ++y) blurLine(&plane[std::size_t(y * w)], &other[std::size_t(y * w)], w, 1, 14);
            for (int x = 0; x < w; ++x) blurLine(&other[std::size_t(x)], &plane[std::size_t(x)], h, w, 14);
        }
    }
    QImage out(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y) {
        QRgb* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const std::size_t i = std::size_t(y * w + x);
            const float r = planes[0][i], g = planes[1][i], b = planes[2][i], grey = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            const auto rich = [grey](float v) { return std::clamp(int(std::lround(grey + (v - grey) * 1.05f)), 0, 255); };
            line[x] = qRgb(rich(r), rich(g), rich(b));
        }
    }
    return out;
}

class FrostResponse final : public QQuickImageResponse {
public:
    explicit FrostResponse(const QString& id)
    {
        if (id.startsWith(u"image://art/")) {
            work([id] { return frost(drawArt(id.mid(12), QSize(640, 0))); });
            return;
        }
        // The network belongs to the main thread.
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, url = QUrl(id)] {
            static QNetworkAccessManager* manager = cached(QCoreApplication::instance(), u"backdrops"_s, 40ll * 1024 * 1024);
            auto* reply = manager->get(ask(url));
            QObject::connect(this, &QObject::destroyed, reply, [reply] { reply->abort(); });
            QObject::connect(reply, &QNetworkReply::finished, this, [this, reply] {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError) {
                    m_error = u"unreachable"_s;
                    emit finished();
                    return;
                }
                work([data = reply->readAll()] {
                    const QImage i = QImage::fromData(data);
                    return i.isNull() ? i : frost(i);
                });
            }, Qt::DirectConnection);
        }, Qt::QueuedConnection);
    }

    ~FrostResponse() override { m_pool.waitForDone(); }

    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }

private:
    template <class F> void work(F make)
    {
        m_pool.start([this, make = std::move(make)] {
            m_image = make();
            if (m_image.isNull()) m_error = u"not a picture"_s;
            emit finished();
        });
    }
    QThreadPool m_pool;
    QImage m_image;
    QString m_error;
};

class Frost final : public QQuickAsyncImageProvider {
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize&) override { return new FrostResponse(QUrl::fromPercentEncoding(id.toUtf8())); }
};

class Art final : public QQuickImageProvider {
public:
    Art() : QQuickImageProvider(Image, ForceAsynchronousImageLoading) {}
    QImage requestImage(const QString& id, QSize* size, const QSize& asked) override
    {
        const QImage i = drawArt(id, asked);
        if (size) *size = i.size();
        return i;
    }
};

class Qr final : public QQuickImageProvider {
public:
    Qr() : QQuickImageProvider(Image) {}
    QImage requestImage(const QString& id, QSize* size, const QSize&) override
    {
        QRcode* code = QRcode_encodeString(QUrl::fromPercentEncoding(id.toUtf8()).toUtf8().constData(), 0, QR_ECLEVEL_M, QR_MODE_8, 1);
        if (!code) return {};
        QImage i(code->width, code->width, QImage::Format_RGB32);
        for (int y = 0; y < code->width; ++y) for (int x = 0; x < code->width; ++x) i.setPixel(x, y, code->data[y * code->width + x] & 1 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
        QRcode_free(code);
        if (size) *size = i.size();
        return i;
    }
};

} // namespace

void installImages(QQmlEngine* engine)
{
    static Factory factory;
    engine->setNetworkAccessManagerFactory(&factory);
    engine->addImageProvider(u"frost"_s, new Frost);
    engine->addImageProvider(u"art"_s, new Art);
    engine->addImageProvider(u"qr"_s, new Qr);
}

} // namespace kumori
