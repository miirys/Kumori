#include "ui/AdPicture.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>

namespace kumori {

void AdPicture::setAds(AdBreak* ads)
{
    if (ads == m_ads) return;
    if (m_ads) disconnect(m_ads, nullptr, this, nullptr);
    m_ads = ads;
    if (ads) connect(ads, &AdBreak::pictureChanged, this, &QQuickItem::update);
    emit adsChanged();
    update();
}

QSGNode* AdPicture::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    const QImage now = m_ads ? m_ads->picture() : QImage();
    auto* node = static_cast<QSGSimpleTextureNode*>(old);
    if (now.isNull() && m_last.isNull()) {
        delete node;
        return nullptr;
    }
    const bool fresh = !now.isNull() && now.cacheKey() != m_last.cacheKey();
    if (fresh) m_last = now;
    if (!node) {
        node = new QSGSimpleTextureNode;
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }
    if (fresh || !node->texture()) node->setTexture(window()->createTextureFromImage(m_last, QQuickWindow::TextureIsOpaque));
    const QSizeF size = QSizeF(m_last.size()).scaled(this->size(), Qt::KeepAspectRatio);
    node->setRect(QRectF(QPointF((width() - size.width()) / 2, (height() - size.height()) / 2), size));
    return node;
}

} // namespace kumori
