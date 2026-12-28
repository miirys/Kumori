#include "ui/FrameGraph.h"

#include "stream/media/PictureFeed.h"

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <cmath>

namespace kumori {

namespace {

constexpr int Corners = 8, Indices = 18; // of a bar: itself, and at each side a pixel in which it runs out

struct Ink {
    int red, green, blue;
};

class Bars final : public QSGGeometryNode {
public:
    explicit Bars(std::shared_ptr<PictureFeed> feed) : m_feed(std::move(feed)), m_geometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), Trace::Bars * Corners, Trace::Bars * Indices)
    {
        setFlag(UsePreprocess);
        m_geometry.setDrawingMode(QSGGeometry::DrawTriangles);
        m_geometry.setVertexDataPattern(QSGGeometry::DynamicPattern);
        auto* i = m_geometry.indexDataAsUShort();
        for (int bar = 0; bar < Trace::Bars; ++bar)
            for (int strip = 0; strip < 3; ++strip)
                for (const int corner : {0, 1, 2, 2, 1, 3}) *i++ = quint16(bar * Corners + strip * 2 + corner);
        setGeometry(&m_geometry);
        setMaterial(&m_material);
        m_material.setFlag(QSGMaterial::Blending);
    }

    const PictureFeed* feed() const { return m_feed.get(); }
    void setSize(QSizeF size, double pixel)
    {
        m_size = size;
        m_pixel = pixel;
        fill();
    }
    void preprocess() override
    {
        // Twenty times a second is as often as it can be told apart.
        if (const auto now = PictureFeed::Clock::now(); now - m_at >= std::chrono::milliseconds(50)) {
            m_at = now;
            fill();
        }
    }

private:
    void fill()
    {
        const auto [trace, asked] = m_feed->pace();
        const double step = asked > 0 ? asked : 1000.0 / 60, pitch = m_size.width() / Trace::Bars, high = std::round(m_size.height() / m_pixel) * m_pixel;
        const auto whole = [this](double v) { return std::round(v / m_pixel) * m_pixel; };
        auto* v = m_geometry.vertexDataAsColoredPoint2D();
        for (int i = 0; i < Trace::Bars; ++i) {
            const double ms = trace.bars()[std::size_t(i)];
            // Even steps are a low, level line, and one four times as long reaches the top.
            const float top = float(whole(high - std::clamp(high * ms / (4 * step), m_pixel, high)));
            const float left = float(whole(i * pitch)), right = float(whole(i * pitch + pitch * 0.62)), soft = float(0.5 * m_pixel);
            const Ink ink = ms >= 100 ? Ink{255, 143, 135} : ms >= std::max(33.0, 2.5 * step) ? Ink{255, 199, 77} : Ink{255, 255, 255};
            // What was long ago gives way.
            const double strong = (0.5 + 0.5 * std::clamp((ms / step - 1.5) / 1.5, 0.0, 1.0)) * std::min(1.0, (i + 1) / 6.0) * (ms > 0 ? 1 : 0.5);
            const auto part = [strong](int c) { return uchar(std::lround(c * strong)); };
            const uchar r = part(ink.red), g = part(ink.green), b = part(ink.blue), a = part(255);
            const auto side = [&](float x, bool there) {
                for (const float y : {top, float(high)}) (v++)->set(x, y, there ? r : 0, there ? g : 0, there ? b : 0, there ? a : 0);
            };
            side(left - soft, false);
            side(left + soft, true);
            side(right - soft, true);
            side(right + soft, false);
        }
        markDirty(DirtyGeometry);
    }

    std::shared_ptr<PictureFeed> m_feed;
    QSGGeometry m_geometry;
    QSGVertexColorMaterial m_material;
    QSizeF m_size;
    double m_pixel = 1;
    PictureFeed::Clock::time_point m_at{};
};

} // namespace

FrameGraph::FrameGraph(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &FrameGraph::changed, this, &QQuickItem::update);
}

void FrameGraph::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) update();
}

QSGNode* FrameGraph::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    auto* node = static_cast<Bars*>(old);
    const auto feed = m_player ? m_player->feed() : nullptr;
    if (node && node->feed() != feed.get()) delete std::exchange(node, nullptr);
    if (!feed || size().isEmpty()) {
        delete node;
        return nullptr;
    }
    if (!node) node = new Bars(feed);
    node->setSize(size(), m_pixel > 0 ? m_pixel : 1);
    return node;
}

} // namespace kumori
