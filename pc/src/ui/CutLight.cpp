#include "ui/CutLight.h"

#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGTexture>
#include <QSGTextureProvider>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <numbers>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

// As cut.frag has them.
struct Numbers {
    float part[4] = {0, 0, 1, 1}, drift[4] = {}, size[2] = {1, 1}, opacity = 1, light = 1;
};

class CutMaterial final : public QSGMaterial {
public:
    CutMaterial() { setFlag(NoBatching | Blending); }
    QSGMaterialType* type() const override
    {
        static QSGMaterialType type;
        return &type;
    }
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;
    int compare(const QSGMaterial* other) const override { return this < other ? -1 : this > other ? 1 : 0; }
    QSGTexture* texture = nullptr;
    Numbers numbers;
};

class CutShader final : public QSGMaterialShader {
public:
    CutShader()
    {
        setShaderFileName(VertexStage, u":/shaders/cut.vert.qsb"_s);
        setShaderFileName(FragmentStage, u":/shaders/cut.frag.qsb"_s);
    }
    bool updateUniformData(RenderState& state, QSGMaterial* material, QSGMaterial*) override
    {
        char* data = state.uniformData()->data();
        if (state.isMatrixDirty()) std::memcpy(data, state.combinedMatrix().constData(), 64);
        Numbers now = static_cast<CutMaterial*>(material)->numbers;
        now.opacity = state.opacity();
        std::memcpy(data + 64, &now, sizeof(now));
        return true;
    }
    void updateSampledImage(RenderState& state, int, QSGTexture** texture, QSGMaterial* material, QSGMaterial*) override
    {
        *texture = static_cast<CutMaterial*>(material)->texture;
        (*texture)->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
    }
};

QSGMaterialShader* CutMaterial::createShader(QSGRendererInterface::RenderMode) const { return new CutShader; }

class CutNode final : public QSGGeometryNode {
public:
    CutNode() : m_geometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
    {
        m_geometry.setDrawingMode(QSGGeometry::DrawTriangleStrip);
        setGeometry(&m_geometry);
        setMaterial(&material);
        setFlag(UsePreprocess);
    }
    // Right before a frame is drawn, whoever asked for it.
    void preprocess() override
    {
        if (auto* t = qobject_cast<QSGDynamicTexture*>(material.texture)) t->updateTexture();
        if (!wanders && m_much == 0) return;
        const auto now = Clock::now();
        const double passed = std::chrono::duration<double>(now - m_last).count();
        m_last = now;
        if (passed > 0.25) return; // nothing was drawn for a while, or it only sets off
        // It comes over eight seconds, from the light it follows, and is gone within one.
        m_much = std::clamp(m_much + (wanders ? passed / 8 : -passed), 0.0, 1.0);
        constexpr double turn = 2 * std::numbers::pi;
        m_first = std::fmod(m_first + turn * passed / 19, turn);
        m_second = std::fmod(m_second + turn * passed / 31, turn);
        const double much = m_much * m_much * (3 - 2 * m_much);
        const float drift[4] = {float(much), float(m_first), float(m_second), 0};
        std::memcpy(material.numbers.drift, drift, sizeof(drift));
        markDirty(DirtyMaterial);
    }
    CutMaterial material;
    bool wanders = false;

private:
    using Clock = std::chrono::steady_clock;
    QSGGeometry m_geometry;
    Clock::time_point m_last{};
    double m_much = 0, m_first = 0, m_second = 0;
};

} // namespace

CutLight::CutLight(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    for (auto changed : {&CutLight::sourceChanged, &CutLight::lightChanged, &CutLight::wandersChanged}) connect(this, changed, this, &QQuickItem::update);
}

void CutLight::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    update();
}

QSGNode* CutLight::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    const auto* provider = m_source ? m_source->textureProvider() : nullptr;
    auto* texture = provider ? provider->texture() : nullptr;
    if (!texture || width() <= 0 || height() <= 0) {
        delete old;
        return nullptr;
    }
    auto* node = old ? static_cast<CutNode*>(old) : new CutNode;
    texture->setFiltering(QSGTexture::Nearest);
    node->material.texture = texture;
    node->wanders = m_wanders;
    auto& numbers = node->material.numbers;
    const QRectF part = texture->normalizedTextureSubRect();
    const float values[4] = {float(part.x()), float(part.y()), float(part.width()), float(part.height())};
    std::memcpy(numbers.part, values, sizeof(values));
    numbers.size[0] = float(width()), numbers.size[1] = float(height());
    numbers.light = float(m_light);
    QSGGeometry::updateTexturedRectGeometry(node->geometry(), boundingRect(), {0, 0, 1, 1});
    node->markDirty(QSGNode::DirtyGeometry | QSGNode::DirtyMaterial);
    return node;
}

} // namespace kumori
