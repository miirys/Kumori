#include "ui/HdrLayer.h"

#include "ui/HdrWindow.h"
#include "ui/InStep.h"

#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGTexture>
#include <QSGTextureProvider>

#include <cstring>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

class LayerMaterial final : public QSGMaterial {
public:
    QSGMaterialType* type() const override
    {
        static QSGMaterialType type;
        return &type;
    }
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;
    QSGTexture* texture = nullptr;
    const HdrWindow* window = nullptr;
};

class LayerShader final : public QSGMaterialShader {
public:
    LayerShader()
    {
        setShaderFileName(VertexStage, u":/shaders/hdr-layer.vert.qsb"_s);
        setShaderFileName(FragmentStage, u":/shaders/hdr-layer.frag.qsb"_s);
    }
    bool updateUniformData(RenderState& state, QSGMaterial* material, QSGMaterial*) override
    {
        char* data = state.uniformData()->data();
        if (state.isMatrixDirty()) std::memcpy(data, state.combinedMatrix().constData(), 64);
        const auto* window = static_cast<LayerMaterial*>(material)->window;
        const float rest[2] = {state.opacity(), window && window->on() ? 1.f : 0.f};
        std::memcpy(data + 64, rest, sizeof(rest));
        return true;
    }
    void updateSampledImage(RenderState& state, int, QSGTexture** texture, QSGMaterial* material, QSGMaterial*) override
    {
        *texture = static_cast<LayerMaterial*>(material)->texture;
        (*texture)->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
    }
};

QSGMaterialShader* LayerMaterial::createShader(QSGRendererInterface::RenderMode) const { return new LayerShader; }

class LayerNode final : public QSGGeometryNode {
public:
    LayerNode() : m_geometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
    {
        m_geometry.setDrawingMode(QSGGeometry::DrawTriangleStrip);
        material.setFlag(QSGMaterial::NoBatching | QSGMaterial::Blending);
        setGeometry(&m_geometry);
        setMaterial(&material);
        setFlag(UsePreprocess);
    }
    void preprocess() override
    {
        if (auto* t = qobject_cast<QSGDynamicTexture*>(material.texture)) t->updateTexture();
    }
    LayerMaterial material;

private:
    QSGGeometry m_geometry;
};

} // namespace

HdrLayer::HdrLayer(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &HdrLayer::sourceChanged, this, &QQuickItem::update);
    connect(this, &HdrLayer::partChanged, this, &QQuickItem::update);
}

void HdrLayer::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    update();
}

QSGNode* HdrLayer::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    const auto* provider = m_source ? m_source->textureProvider() : nullptr;
    auto* texture = provider ? provider->texture() : nullptr;
    if (!texture) {
        delete old;
        return nullptr;
    }
    // The layer follows the picture within the same frame and need not ask for another.
    InStep::quiet(m_source);
    auto* node = old ? static_cast<LayerNode*>(old) : new LayerNode;
    texture->setFiltering(QSGTexture::Nearest);
    node->material.texture = texture;
    node->material.window = HdrWindow::of(window());
    QSGGeometry::updateTexturedRectGeometry(node->geometry(), m_part.isEmpty() ? boundingRect() : m_part, texture->normalizedTextureSubRect());
    node->markDirty(QSGNode::DirtyGeometry | QSGNode::DirtyMaterial);
    return node;
}

} // namespace kumori
