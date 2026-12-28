#include "ui/GamePointer.h"

#include "input/StreamInput.h"
#include "ui/Shell.h"

#include <QQuickWindow>
#include <QSGImageNode>

#include <utility>

namespace kumori {

GamePointer::GamePointer(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(Shell::instance()->input(), &StreamInput::pointerMoved, this, &GamePointer::show);
}

void GamePointer::show(QPointF at, const QImage& picture, QPoint hotspot)
{
    const bool was = up();
    if (m_picture.cacheKey() != picture.cacheKey()) {
        m_picture = picture;
        m_fresh = true;
        update();
    }
    if (up() && window()) {
        const double ratio = window()->devicePixelRatio();
        setSize(QSizeF(picture.size()) / ratio);
        // On whole pixels, or it would blur on the way.
        const QPointF corner = ((at * ratio - QPointF(hotspot)).toPoint()).toPointF() / ratio;
        setPosition(parentItem() ? parentItem()->mapFromScene(corner) : corner);
    }
    if (was != up()) emit upChanged();
}

QSGNode* GamePointer::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    auto* node = static_cast<QSGImageNode*>(old);
    if (m_picture.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
        m_fresh = true;
    }
    if (std::exchange(m_fresh, false)) node->setTexture(window()->createTextureFromImage(m_picture, QQuickWindow::TextureHasAlphaChannel));
    node->setRect(boundingRect());
    return node;
}

} // namespace kumori
