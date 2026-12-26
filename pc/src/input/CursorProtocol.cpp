#include "input/CursorProtocol.h"

#include <QBuffer>
#include <QByteArray>
#include <QImageReader>
#include <QLoggingCategory>

#include <algorithm>
#include <cmath>

namespace kumori {

Q_LOGGING_CATEGORY(lcPointer, "kumori.input.pointer")

namespace {

constexpr int kLargestPointer = 512;
constexpr std::size_t kMostImages = 256;

using Bytes = std::span<const std::uint8_t>;

std::uint32_t little(Bytes b, std::size_t at, int width)
{
    std::uint32_t v = 0;
    for (int i = 0; i < width; ++i)
        v |= std::uint32_t(b[at + i]) << (8 * i);
    return v;
}

// Native rigs write a pointer as a 32 bit BMP with the oldest header. Qt takes those as opaque,
// though the fourth byte of each pixel says how much of it shows.
void restoreAlpha(QImage& image, Bytes file)
{
    if (file.size() < 54 || file[0] != 'B' || file[1] != 'M' || little(file, 28, 2) != 32 || little(file, 30, 4) != 0)
        return;
    const int width = image.width(), height = image.height();
    const std::size_t first = little(file, 10, 4), count = std::size_t(width) * height;
    if (first + count * 4 > file.size())
        return;
    std::uint32_t any = 0;
    for (std::size_t i = 0; i < count; ++i)
        any |= little(file, first + i * 4, 4);
    if (any && !qAlpha(any))
        return; // colours, but the fourth byte was never filled in
    const bool bottomUp = std::int32_t(little(file, 22, 4)) > 0;
    image = QImage(width, height, QImage::Format_ARGB32);
    std::size_t at = first;
    for (int y = 0; y < height; ++y) {
        auto* row = reinterpret_cast<QRgb*>(image.scanLine(bottomUp ? height - 1 - y : y));
        for (int x = 0; x < width; ++x, at += 4)
            row[x] = little(file, at, 4);
    }
}

QImage decode(QByteArray file)
{
    const auto fits = [](QSize s) { return s.width() <= kLargestPointer && s.height() <= kLargestPointer; };
    QBuffer buffer(&file);
    QImageReader reader(&buffer);
    // Asked first, because a few broken bytes can claim a size that takes all memory to unpack.
    if (!fits(reader.size()))
        return {};
    QImage image = reader.read();
    if (image.isNull() || !fits(image.size()))
        return {};
    restoreAlpha(image, {reinterpret_cast<const std::uint8_t*>(file.constData()), std::size_t(file.size())});
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// Windows never shows its desktop smaller than 100 percent. A lower number is broken, and would make
// the pointer huge here.
double scaleFrom(std::uint32_t percent)
{
    return std::max(percent, 100u) / 100.0;
}

bool isBlank(const QImage& image)
{
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        if (std::any_of(row, row + image.width(), [](QRgb p) { return qAlpha(p) != 0; }))
            return false;
    }
    return !image.isNull();
}

} // namespace

std::optional<CursorMessage> readChannelCursor(Bytes b)
{
    // kind, id, hotspot x, hotspot y, type name length, type name, image length (u16),
    // image as base64 text, then maybe the position (u16, u16), then maybe the scale x100 (u16).
    if (b.size() < 7 || b[0] > 1)
        return {};
    std::size_t at = 5 + b[4];
    if (at + 2 > b.size())
        return {};
    const std::size_t length = little(b, at, 2);
    at += 2;
    if (at + length > b.size())
        return {};

    CursorMessage m;
    m.custom = b[0] == 1;
    m.id = b[1];
    const Bytes text = b.subspan(at, length);
    at += length;
    if (at + 4 <= b.size()) {
        m.position.emplace(std::uint16_t(little(b, at, 2)), std::uint16_t(little(b, at + 2, 2)));
        at += 4;
    }
    double scale = 1;
    if (at + 2 <= b.size())
        scale = scaleFrom(little(b, at, 2));
    if (m.custom && !text.empty()) {
        const auto file = QByteArray::fromBase64(
            QByteArray::fromRawData(reinterpret_cast<const char*>(text.data()), qsizetype(text.size())));
        const QImage pixels = decode(file);
        // The systems refuse a pointer that points from outside its own image.
        m.image = PointerImage{pixels, QPoint(std::clamp<int>(b[2], 0, std::max(0, pixels.width() - 1)),
                                              std::clamp<int>(b[3], 0, std::max(0, pixels.height() - 1))), scale};
    }
    return m;
}

std::optional<CursorMessage> readSystemCursor(Bytes b)
{
    // id (u32), then maybe the position, then maybe a byte that is 1 when the game keeps its pointer
    // inside the window. That byte does not say whether there is a pointer: only id 0 hides it.
    if (b.size() < 4)
        return {};
    CursorMessage m;
    m.id = little(b, 0, 4);
    if (b.size() >= 8)
        m.position.emplace(std::uint16_t(little(b, 4, 2)), std::uint16_t(little(b, 6, 2)));
    return m;
}

std::optional<CursorMessage> readBitmapCursor(Bytes b)
{
    // id (u32), image length (u16). With an image: two bytes of unknown use, hotspot x and y (u16),
    // the image as a BMP file. Then maybe the position (u16, u16), maybe the byte that
    // `readSystemCursor` describes, maybe the scale in percent (u16).
    if (b.size() < 6)
        return {};
    const std::size_t length = little(b, 4, 2), head = length ? 12 : 6;
    std::size_t at = head + length;
    if (at > b.size())
        return {};
    CursorMessage m;
    m.custom = true;
    m.id = little(b, 0, 4);
    if (at + 4 <= b.size()) {
        m.position.emplace(std::uint16_t(little(b, at, 2)), std::uint16_t(little(b, at + 2, 2)));
        at += 4;
    }
    // Rigs have been seen pushing shapes all through mouse-look. The one that ends it has a place.
    m.endsMouseLook = m.position.has_value();
    if (length) {
        QImage pixels = decode(QByteArray(reinterpret_cast<const char*>(b.data() + head), qsizetype(length)));
        const QPoint hotspot(int(little(b, 8, 2)), int(little(b, 10, 2)));
        if (!pixels.rect().contains(hotspot))
            pixels = {};
        m.image = PointerImage{pixels, hotspot, at + 3 <= b.size() ? scaleFrom(little(b, at + 1, 2)) : 1};
    }
    return m;
}

void CursorModel::apply(const CursorMessage& m)
{
    const bool wasRelative = relative();
    if (m.custom && m.image) {
        // Ids are the rig's own handles and may be reused, so the newest image wins. One that does
        // not decode is kept as well: later messages only name its id.
        if (m_images.size() >= kMostImages && !m_images.contains(m.id))
            m_images.erase(std::ranges::find_if(m_images, [this](const auto& e) { return &e.second != m_image; }));
        auto& kept = m_images[m.id];
        kept = *m.image;
        kept.blank = isBlank(kept.pixels);
        if (kept.pixels.isNull())
            qCWarning(lcPointer) << "pointer" << m.id << "came as an image that could not be read";
    }
    if (m.custom && wasRelative && !m.endsMouseLook)
        return;
    m_image = nullptr;
    m_unreadable = false;
    m_shape = PointerShape::Arrow;
    if (m.custom) {
        const auto known = m_images.find(m.id);
        if (known == m_images.end())
            qCWarning(lcPointer) << "pointer" << m.id << "was named but never sent";
        else if (known->second.pixels.isNull())
            m_unreadable = true;
        else
            m_image = &known->second;
    } else if (m.id < kPointerShapeCount) {
        m_shape = PointerShape(m.id);
    }
    m_reappearance.reset();
    if (wasRelative && !relative() && m.position)
        m_reappearance = QPointF(m.position->first / 65535.0, m.position->second / 65535.0);
}

PointerImage fitToScreen(const PointerImage& image, double devicePixelRatio)
{
    const double wanted = devicePixelRatio / image.scale;
    const int times = wanted >= 1.499 && wanted < 1.999 ? 2 : std::max(1, int(std::floor(wanted + 0.001)));
    if (times == 1)
        return image;
    return {image.pixels.scaled(image.pixels.size() * times, Qt::IgnoreAspectRatio, Qt::FastTransformation),
            image.hotspot * times, image.scale, image.blank};
}

} // namespace kumori
