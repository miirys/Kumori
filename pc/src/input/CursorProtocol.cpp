#include "input/CursorProtocol.h"

#include <QByteArray>
#include <QLoggingCategory>

#include <algorithm>
#include <array>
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

QImage decode(const QByteArray& file)
{
    QImage image = QImage::fromData(file);
    if (image.isNull() || image.width() > kLargestPointer || image.height() > kLargestPointer)
        return {};
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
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
    if (at + 2 <= b.size()) {
        const auto hundredths = little(b, at, 2);
        if (hundredths > 0)
            scale = hundredths / 100.0;
    }
    if (m.custom && !text.empty()) {
        const auto file = QByteArray::fromBase64(
            QByteArray::fromRawData(reinterpret_cast<const char*>(text.data()), qsizetype(text.size())));
        m.image = PointerImage{decode(file), QPoint(b[2], b[3]), scale};
    }
    return m;
}

std::optional<CursorMessage> readSystemCursor(Bytes b)
{
    // id (u32), then maybe the position. Longer payloads have been seen described with a
    // visibility byte behind that; it was never confirmed, and id 0 already says "hidden".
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
    if (auto same = readChannelCursor(b); same && same->custom && same->image && !same->image->pixels.isNull())
        return same;

    // The official client logs an id and a size for this command, in that order. These are the
    // plain ways to lay out the rest: i id, s image bytes, w/h dimensions, x/y hotspot, two-byte
    // fields in capitals. A payload has to match one exactly, down to its last byte.
    static constexpr std::array<const char*, 12> kLayouts{
        "iswhxy", "isxywh", "iwhxys", "ixywhs", "iwhxy", "ixywh",
        "isWHXY", "isXYWH", "iWHXYs", "iXYWHs", "iWHXY", "iXYWH",
    };
    std::optional<CursorMessage> found;
    for (const char* layout : kLayouts) {
        std::uint32_t id = 0, size = 0, w = 0, h = 0, x = 0, y = 0;
        bool sized = false, fits = true;
        std::size_t at = 0;
        for (const char* f = layout; *f && fits; ++f) {
            const int width = *f < 'a' ? 2 : 4;
            if (at + width > b.size()) {
                fits = false;
                break;
            }
            const auto v = little(b, at, width);
            at += width;
            switch (*f | 0x20) {
            case 'i': id = v; break;
            case 's': size = v; sized = true; break;
            case 'w': w = v; break;
            case 'h': h = v; break;
            case 'x': x = v; break;
            case 'y': y = v; break;
            }
        }
        if (!fits || w == 0 || h == 0 || w > kLargestPointer || h > kLargestPointer || x >= w || y >= h)
            continue;
        const std::size_t left = b.size() - at;
        // Behind the image there may be the position, as in the messages that are known.
        for (const std::size_t tail : {std::size_t(0), std::size_t(4)}) {
            if (left <= tail)
                continue;
            const std::size_t length = left - tail;
            if (sized && size != length)
                continue;
            QImage pixels;
            const auto* data = b.data() + at;
            if (length == std::size_t(w) * h * 4)
                pixels = QImage(data, int(w), int(h), int(w) * 4, QImage::Format_ARGB32)
                             .convertToFormat(QImage::Format_ARGB32_Premultiplied);
            else
                pixels = decode(QByteArray(reinterpret_cast<const char*>(data), qsizetype(length)));
            if (pixels.size() != QSize(int(w), int(h)))
                continue;
            CursorMessage m;
            m.custom = true;
            m.id = id;
            m.image = PointerImage{pixels, QPoint(int(x), int(y)), 1};
            if (tail)
                m.position.emplace(std::uint16_t(little(b, at + length, 2)), std::uint16_t(little(b, at + length + 2, 2)));
            // Native rigs have been seen pushing shapes all through mouse-look.
            m.endsMouseLook = m.position.has_value();
            // Two readings that disagree about where the pointer points mean neither is proven.
            if (found && (found->image->pixels.size() != pixels.size() || found->image->hotspot != m.image->hotspot))
                return {};
            if (!found)
                found = std::move(m);
        }
    }
    return found;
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
    m_shape = PointerShape::Arrow;
    if (m.custom) {
        const auto known = m_images.find(m.id);
        if (known == m_images.end())
            qCWarning(lcPointer) << "pointer" << m.id << "was named but never sent";
        else if (!known->second.pixels.isNull())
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
