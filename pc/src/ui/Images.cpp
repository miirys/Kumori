#include "ui/Images.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QImageReader>
#include <QLinearGradient>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QQmlEngine>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>
#include <QUrl>

#include <qrencode.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

// Pictures of games never change under one address, so what is on disk is good. There is a folder for the
// tiles, one for the pictures that fill the window or a panel, and one for what is worked over. Each has a
// limit of its own, so that a few large ones cannot push out the tiles of a whole library.
constexpr qint64 Mega = 1024 * 1024;
struct Folder {
    const char16_t* name;
    qint64 most;
};
constexpr Folder Tiles{u"tiles", 160 * Mega}, Large{u"art", 240 * Mega}, Others{u"backdrops", 40 * Mega};

void keep(QNetworkAccessManager* m, const Folder& folder)
{
    auto* disk = new QNetworkDiskCache(m);
    disk->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u'/' + QString::fromUtf16(folder.name));
    disk->setMaximumCacheSize(folder.most);
    m->setCache(disk);
    m->setTransferTimeout(20000);
}

QNetworkRequest ask(const QUrl& url)
{
    QNetworkRequest r(url);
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
        keep(m, Large);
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
QImage smaller(QImage logo, int tile)
{
    if (logo.isNull() || tile <= 0) return logo;
    const double shape = double(logo.width()) / logo.height(), high = tile * 9 / 16.0, grown = 1.09;
    const double shown = grown * std::min({std::sqrt(tile * high * 0.125 * shape), tile * 0.62, high * 0.36 * shape});
    while (logo.width() / 2 >= shown && logo.height() >= 4) logo = halved(logo.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    return logo;
}

// A tile's picture, no larger than the tile needs it and never smaller: one wider than a tile is cut at
// its sides, so there it is the height that counts.
QImage forTile(const QByteArray& data, int wide)
{
    QBuffer from;
    from.setData(data);
    QImageReader reader(&from);
    if (const QSize full = reader.size(); full.isValid() && wide > 0) {
        const double by = std::max(double(wide) / full.width(), wide * 9 / 16.0 / full.height());
        if (by < 1) reader.setScaledSize({int(std::ceil(full.width() * by)), int(std::ceil(full.height() * by))});
    }
    const QImage i = reader.read();
    // As the graphics card takes it, so that the window has nothing left to do.
    return i.isNull() ? i : i.convertToFormat(i.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
}

// Something to be made of a picture from the network, or of a made-up one.
struct Job {
    QUrl url;
    const Folder* folder = nullptr;
    std::function<QImage(const QByteArray&)> make;
    std::function<QImage()> draw; // in place of all that, for one that is made up
    std::function<void(const QImage&, const QString&)> done;
    std::atomic<bool> wanted = true;
    // The fetcher's:
    quint64 turn = 0;
    bool begun = false;
    QNetworkReply* reply = nullptr;
};

// Fetches on a thread of its own: with the answers for a whole library's pictures, and reading and writing
// them on disk, the interface would miss frames. A few at a time, and of those that wait the ones on screen
// come first (`Artwork::first`), then the others as they were asked for. After a long drag of the bar, what
// was passed on the way would otherwise be fetched before what is there to be seen.
class Fetcher final : public QThread {
public:
    static Fetcher& instance()
    {
        static Fetcher one;
        return one;
    }
    void add(const std::shared_ptr<Job>& job, bool first)
    {
        QMetaObject::invokeMethod(&m_home, [this, job, first] {
            job->turn = first ? ++m_turns : m_first.value(job->url);
            m_waiting.append(job);
            next();
        }, Qt::QueuedConnection);
    }
    void drop(const std::shared_ptr<Job>& job)
    {
        if (!job->wanted.exchange(false)) return;
        QMetaObject::invokeMethod(&m_home, [this, job] {
            if (job->reply) job->reply->abort();
            else if (!job->begun && m_waiting.removeOne(job)) job->done({}, u"not wanted"_s);
        }, Qt::QueuedConnection);
    }
    void first(const QUrl& url, bool on)
    {
        QMetaObject::invokeMethod(&m_home, [this, url, on] {
            // Remembered as well, since it may be on its way here still, or be asked for again at another size.
            if (m_first.size() > 400) m_first.clear();
            const quint64 turn = on ? ++m_turns : 0;
            if (on) m_first[url] = turn;
            else m_first.remove(url);
            for (const auto& job : std::as_const(m_waiting)) if (job->url == url) job->turn = turn;
        }, Qt::QueuedConnection);
    }

private:
    static constexpr int Most = 10;

    Fetcher()
    {
        m_home.moveToThread(this);
        // Not every core at once.
        m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() - 1, 2, 4));
        start();
        qAddPostRoutine([] { // while there still is an app
            instance().quit();
            instance().wait();
            instance().m_pool.clear();
            instance().m_pool.waitForDone();
        });
    }
    void next()
    {
        while (m_busy < Most && !m_waiting.isEmpty()) {
            const auto best = std::max_element(m_waiting.cbegin(), m_waiting.cend(), [](const auto& a, const auto& b) { return a->turn < b->turn; });
            const auto job = *best;
            m_waiting.erase(best);
            job->begun = true;
            ++m_busy;
            if (job->draw) { work(job, job->draw); continue; }
            job->reply = from(*job->folder)->get(ask(job->url));
            QObject::connect(job->reply, &QNetworkReply::finished, &m_home, [this, job] {
                auto* reply = std::exchange(job->reply, nullptr);
                reply->deleteLater();
                if (reply->error() == QNetworkReply::NoError) work(job, [job, data = reply->readAll()] { return job->make(data); });
                else over(job, {}, u"unreachable"_s);
            });
        }
    }
    void work(const std::shared_ptr<Job>& job, std::function<QImage()> make)
    {
        m_pool.start([this, job, make = std::move(make)] {
            const QImage made = job->wanted ? make() : QImage();
            QMetaObject::invokeMethod(&m_home, [this, job, made] { over(job, made, made.isNull() ? u"not a picture"_s : QString()); }, Qt::QueuedConnection);
        });
    }
    void over(const std::shared_ptr<Job>& job, const QImage& made, const QString& error)
    {
        --m_busy;
        job->done(made, error);
        next();
    }
    QNetworkAccessManager* from(const Folder& folder)
    {
        auto& m = m_managers[&folder];
        if (!m) {
            keep(m = new QNetworkAccessManager, folder);
            connect(this, &QThread::finished, m, &QObject::deleteLater);
        }
        return m;
    }

    QObject m_home; // what is sent here runs on this thread, and all the rest is used there alone
    QThreadPool m_pool;
    QHash<const Folder*, QNetworkAccessManager*> m_managers;
    QList<std::shared_ptr<Job>> m_waiting;
    QHash<QUrl, quint64> m_first;
    quint64 m_turns = 0;
    int m_busy = 0;
};

// What goes out of sight before its turn has come is let go of: it is neither fetched nor read.
class MadeResponse final : public QQuickImageResponse {
public:
    MadeResponse(const std::shared_ptr<Job>& job, bool first) : m_job(job)
    {
        m_out->here = this;
        job->done = [out = m_out](const QImage& image, const QString& error) {
            const QMutexLocker lock(&out->guard);
            if (!out->here) return;
            out->here->m_image = image;
            out->here->m_error = error;
            emit out->here->finished(); // heard on another thread, once this is done
        };
        Fetcher::instance().add(job, first);
    }
    ~MadeResponse() override
    {
        {
            const QMutexLocker lock(&m_out->guard);
            m_out->here = nullptr;
        }
        cancel();
    }
    void cancel() override { Fetcher::instance().drop(m_job); }
    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }

private:
    // Qt may let go of the response while the work goes on.
    struct Out {
        QMutex guard;
        MadeResponse* here = nullptr;
    };
    std::shared_ptr<Out> m_out = std::make_shared<Out>();
    std::shared_ptr<Job> m_job;
    QImage m_image;
    QString m_error;
};

QUrl named(const QString& id) { return QUrl(QUrl::fromPercentEncoding(id.toUtf8())); }
QString drawn(const QUrl& url) { return url.scheme() == u"image" && url.host() == u"art" ? url.path().mid(1) : QString(); }

class Made final : public QQuickAsyncImageProvider {
public:
    using Make = QImage (*)(const QImage&, int);
    Made(Make make, bool first) : m_make(make), m_first(first) {}
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& asked) override
    {
        auto job = std::make_shared<Job>();
        job->url = named(id);
        job->folder = &Others;
        const auto made = [make = m_make, wide = asked.width()](const QImage& i) { return i.isNull() ? i : make(i, wide); };
        job->make = [made](const QByteArray& data) { return made(QImage::fromData(data)); };
        if (const QString art = drawn(job->url); !art.isEmpty()) job->draw = [made, art] { return made(drawArt(art, QSize(640, 0))); };
        return new MadeResponse(job, m_first);
    }

private:
    Make m_make;
    bool m_first;
};

class Tile final : public QQuickAsyncImageProvider {
public:
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& asked) override
    {
        auto job = std::make_shared<Job>();
        job->url = named(id);
        job->folder = &Tiles;
        job->make = [wide = asked.width()](const QByteArray& data) { return forTile(data, wide); };
        if (const QString art = drawn(job->url); !art.isEmpty()) job->draw = [art, asked] { return drawArt(art, asked); };
        return new MadeResponse(job, false);
    }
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

void Artwork::first(const QString& source, bool on)
{
    const auto name = QStringView(source).mid(qMax<qsizetype>(0, source.indexOf(u'/', 8) + 1));
    if (source.startsWith(u"image://")) Fetcher::instance().first(named(name.toString()), on);
}

void installImages(QQmlEngine* engine)
{
    static Factory factory;
    engine->setNetworkAccessManagerFactory(&factory);
    engine->addImageProvider(u"frost"_s, new Made([](const QImage& i, int) { return frost(i); }, true));
    engine->addImageProvider(u"logo"_s, new Made([](const QImage& i, int wide) { return smaller(logo(i), wide); }, false));
    engine->addImageProvider(u"tile"_s, new Tile);
    engine->addImageProvider(u"art"_s, new Art);
    engine->addImageProvider(u"qr"_s, new Qr);
}

} // namespace kumori
