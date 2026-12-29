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
#include <QSemaphore>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>

#include <qrencode.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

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
        // Three passes of a box are a Gaussian for the eye. Any narrower, and what was in the
        // picture is left standing there as blots.
        for (int pass = 0; pass < 3; ++pass) {
            for (int y = 0; y < h; ++y) blurLine(&plane[std::size_t(y * w)], &other[std::size_t(y * w)], w, 1, 30);
            for (int x = 0; x < w; ++x) blurLine(&other[std::size_t(x)], &plane[std::size_t(x)], h, w, 30);
        }
    }
    // Red beside green turns to mud when it is this soft, so all of it leans towards one colour:
    // the strongest the picture has, not the average, which would be the mud again.
    // One row for each part of the colour wheel, and one for what has hardly any colour.
    std::array<std::array<double, 4>, 13> parts{};
    for (int y = 0; y < h; ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(small.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const QColor c(line[x]);
            const double chroma = c.hsvSaturationF() * c.valueF(), weight = chroma < 0.12 ? 0.02 : chroma * chroma;
            auto& part = parts[chroma < 0.12 ? 12 : std::size_t(c.hsvHueF() * 12) % 12];
            part[0] += weight * c.red(); part[1] += weight * c.green(); part[2] += weight * c.blue(); part[3] += weight;
        }
    }
    const auto& own = *std::max_element(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a[3] < b[3]; });
    const double all = std::max(1.0, 0.2126 * own[0] + 0.7152 * own[1] + 0.0722 * own[2]);
    const std::array<float, 3> hue{float(own[0] / all), float(own[1] / all), float(own[2] / all)};
    // How bright that makes it. One strong colour counts as bright whatever its grey says.
    double sum = 0;
    std::array<int, 256> count{};
    for (std::size_t i = 0; i < other.size(); ++i) {
        const float grey = 0.2126f * planes[0][i] + 0.7152f * planes[1][i] + 0.0722f * planes[2][i];
        float most = 0;
        for (std::size_t c = 0; c < 3; ++c) {
            auto& v = planes[c][i];
            v += (grey * hue[c] - v) * 0.8f;
            v = std::max(0.f, grey + (v - grey) * 0.72f);
            most = std::max(most, v);
        }
        const float y = std::max(grey, 0.55f * most);
        sum += y;
        ++count[std::size_t(std::clamp(int(y), 0, 255))];
    }
    float high = 255; // all but a tenth of it is darker
    for (int left = int(other.size()) / 10; high > 0 && (left -= count[std::size_t(high)]) > 0;) --high;
    // Every game's is as dark as the next: a bright one is held down to where the others are.
    const float mean = float(sum / double(other.size())), level = std::min({1.f, 66.f / std::max(mean, 1.f), 96.f / std::max(high, 1.f)});
    QImage out(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y) {
        QRgb* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const std::size_t i = std::size_t(y * w + x);
            const auto held = [level](float v) { return std::clamp(int(std::lround(v * level)), 0, 255); };
            line[x] = qRgb(held(planes[0][i]), held(planes[1][i]), held(planes[2][i]));
        }
    }
    return out;
}

// ---- A game's logo ----

// Cut to what is drawn, so that all of them can be lined up. Dark lettering is meant for a white
// box and is turned white for dark art; the dark edge or plate behind bright lettering stays, and so
// does every colour. A dim logo is held up a little.
QImage logo(const QImage& picture)
{
    if (!picture.hasAlphaChannel()) return {};
    QImage i = picture.convertToFormat(QImage::Format_ARGB32);
    const int w = i.width(), h = i.height();
    const auto most = [](QRgb c) { return std::max({qRed(c), qGreen(c), qBlue(c)}); };
    const auto least = [](QRgb c) { return std::min({qRed(c), qGreen(c), qBlue(c)}); };
    const auto line = [&](int y) { return reinterpret_cast<QRgb*>(i.scanLine(y)); };
    int left = w, top = h, right = -1, bottom = -1;
    double drawn = 0, solid = 0;
    std::vector<char> dark(std::size_t(w * h)), bright(std::size_t(w * h));
    for (int y = 0; y < h; ++y) {
        const QRgb* c = line(y);
        for (int x = 0; x < w; ++x) {
            const int a = qAlpha(c[x]);
            if (a < 24) continue;
            left = std::min(left, x); right = std::max(right, x);
            top = std::min(top, y); bottom = std::max(bottom, y);
            drawn += a;
            if (a < 110) continue;
            ++solid;
            const auto n = std::size_t(y * w + x);
            dark[n] = most(c[x]) < 96 && most(c[x]) - least(c[x]) < 52;
            bright[n] = most(c[x]) >= 165;
        }
    }
    // A picture with a full background is not a logo.
    if (right < left || drawn > 0.97 * 255 * w * h) return {};

    // Every dark shape by itself: lettering has nothing bright along its edge, an outline does.
    constexpr int Reach = 3;
    const auto beside = [&](int x, int y) {
        for (int v = std::max(0, y - Reach); v <= std::min(h - 1, y + Reach); ++v)
            for (int u = std::max(0, x - Reach); u <= std::min(w - 1, x + Reach); ++u) if (bright[std::size_t(v * w + u)]) return true;
        return false;
    };
    std::vector<char> turn(std::size_t(w * h));
    std::vector<int> shape;
    double turned = 0;
    for (int first = 0; first < w * h; ++first) {
        if (dark[std::size_t(first)] != 1) continue;
        shape.assign(1, first);
        dark[std::size_t(first)] = 2;
        int rim = 0, lit = 0;
        for (std::size_t k = 0; k < shape.size(); ++k) {
            const int x = shape[k] % w, y = shape[k] / w;
            bool edge = false;
            for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                const int u = x + dx, v = y + dy;
                if (u < 0 || v < 0 || u >= w || v >= h) continue;
                char& next = dark[std::size_t(v * w + u)];
                if (!next) edge = true;
                if (next == 1) next = 2, shape.push_back(v * w + u);
            }
            if (edge) ++rim, lit += beside(x, y);
        }
        if (shape.size() < 30 || lit > 0.3 * rim) continue;
        for (const int n : shape) turn[std::size_t(n)] = 1;
        turned += double(shape.size());
    }
    if (turned > 0.08 * solid) {
        for (int y = top; y <= bottom; ++y) {
            QRgb* c = line(y);
            for (int x = left; x <= right; ++x) {
                // Its soft edge goes with it.
                int near = 0;
                for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); ++v)
                    for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); ++u) near += turn[std::size_t(v * w + u)];
                if (!near) continue;
                const double t = std::min(1.0, near / 3.0) * std::clamp((150.0 - most(c[x])) / 50, 0.0, 1.0);
                const auto white = [t](int v) { return int(std::lround(v + (std::min(255, 275 - v) - v) * t)); };
                c[x] = qRgba(white(qRed(c[x])), white(qGreen(c[x])), white(qBlue(c[x])), qAlpha(c[x]));
            }
        }
    }
    // Dark lettering on a plate of its own reads by the plate, so there it is the plate that counts.
    double light = 0, weight = 0;
    const bool plate = turned <= 0.08 * solid && double(std::count(dark.begin(), dark.end(), 2)) > 0.2 * solid;
    for (int y = top; y <= bottom; ++y) {
        const QRgb* c = line(y);
        for (int x = left; x <= right; ++x) {
            if (plate && dark[std::size_t(y * w + x)]) continue;
            light += double(qAlpha(c[x])) * most(c[x]);
            weight += qAlpha(c[x]);
        }
    }
    const double lift = std::clamp((plate ? 225 : 165) * weight / std::max(light, 1.0), 1.0, plate ? 1.8 : 1.45);
    if (lift > 1.02) {
        for (int y = top; y <= bottom; ++y) {
            QRgb* c = line(y);
            for (int x = left; x <= right; ++x) {
                if (plate && dark[std::size_t(y * w + x)]) continue;
                const double k = std::min(lift, 255.0 / std::max(most(c[x]), 1));
                c[x] = qRgba(int(std::lround(qRed(c[x]) * k)), int(std::lround(qGreen(c[x]) * k)), int(std::lround(qBlue(c[x]) * k)), qAlpha(c[x]));
            }
        }
    }
    return i.copy(left, top, right - left + 1, bottom - top + 1);
}

// Half as wide and high, each dot the mean of four, as the graphics card makes its smaller copies.
QImage halved(const QImage& i)
{
    const int w = i.width() / 2, h = i.height() / 2;
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        const QRgb* a = reinterpret_cast<const QRgb*>(i.constScanLine(2 * y));
        const QRgb* b = reinterpret_cast<const QRgb*>(i.constScanLine(2 * y + 1));
        QRgb* to = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const std::array<QRgb, 4> four{a[2 * x], a[2 * x + 1], b[2 * x], b[2 * x + 1]};
            QRgb mean = 0;
            for (const int shift : {24, 16, 8, 0}) {
                unsigned sum = 2;
                for (const QRgb c : four) sum += c >> shift & 0xff;
                mean |= sum / 4 << shift;
            }
            to[x] = mean;
        }
    }
    return out;
}

// A logo comes 640 wide and is shown a good deal smaller. The card would read only the smaller copies it
// makes of it, so the large one is not kept: that looks the same and takes a quarter of the memory, or
// less. `tile` is how many dots wide the tile is, and the rest is as in Card.qml.
QImage forTile(QImage logo, int tile)
{
    if (logo.isNull() || tile <= 0) return logo;
    const double shape = double(logo.width()) / logo.height(), high = tile * 9 / 16.0, grown = 1.09;
    const double shown = grown * std::min({std::sqrt(tile * high * 0.125 * shape), tile * 0.62, high * 0.36 * shape});
    while (logo.width() / 2 >= shown && logo.height() >= 4) logo = halved(logo.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    return logo;
}

class MadeResponse final : public QQuickImageResponse {
public:
    MadeResponse(const QString& id, std::function<QImage(const QImage&)> make)
    {
        if (id.startsWith(u"image://art/")) {
            work([id, make] { return make(drawArt(id.mid(12), QSize(640, 0))); });
            return;
        }
        // The network belongs to the main thread.
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, make, url = QUrl(id)] {
            static QNetworkAccessManager* manager = cached(QCoreApplication::instance(), u"backdrops"_s, 40ll * 1024 * 1024);
            auto* reply = manager->get(ask(url));
            QObject::connect(this, &QObject::destroyed, reply, [reply] { reply->abort(); });
            QObject::connect(reply, &QNetworkReply::finished, this, [this, make, reply] {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError) {
                    m_error = u"unreachable"_s;
                    emit finished();
                    return;
                }
                work([make, data = reply->readAll()] {
                    const QImage i = QImage::fromData(data);
                    return i.isNull() ? i : make(i);
                });
            }, Qt::DirectConnection);
        }, Qt::QueuedConnection);
    }

    ~MadeResponse() override { m_idle->acquire(); }

    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }

private:
    template <class F> void work(F make)
    {
        // Two at a time, so that a large library does not take every core at once.
        static QThreadPool pool;
        pool.setMaxThreadCount(2);
        m_idle->acquire();
        pool.start([this, idle = m_idle, make = std::move(make)] {
            m_image = make();
            if (m_image.isNull()) m_error = u"not a picture"_s;
            emit finished();
            idle->release(); // the last thing to touch it, since the other side may delete us now
        });
    }
    std::shared_ptr<QSemaphore> m_idle = std::make_shared<QSemaphore>(1);
    QImage m_image;
    QString m_error;
};

class Made final : public QQuickAsyncImageProvider {
public:
    // `fit` makes what is made as small as the width asked for allows.
    explicit Made(QImage (*make)(const QImage&), QImage (*fit)(QImage, int) = nullptr) : m_make(make), m_fit(fit) {}
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& asked) override
    {
        return new MadeResponse(QUrl::fromPercentEncoding(id.toUtf8()), [make = m_make, fit = m_fit, wide = asked.width()](const QImage& i) { return fit ? fit(make(i), wide) : make(i); });
    }

private:
    QImage (*m_make)(const QImage&);
    QImage (*m_fit)(QImage, int);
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
    engine->addImageProvider(u"frost"_s, new Made(frost));
    engine->addImageProvider(u"logo"_s, new Made(logo, forTile));
    engine->addImageProvider(u"art"_s, new Art);
    engine->addImageProvider(u"qr"_s, new Qr);
}

} // namespace kumori
