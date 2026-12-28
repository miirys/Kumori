#include "ui/InStep.h"

#include <QQuickWindow>
#include <QSGTexture>
#include <QSGTextureProvider>

namespace kumori {

void InStep::itemChange(ItemChange change, const ItemChangeData& data)
{
    if (change == ItemSceneChange) {
        disconnect(m_synced);
        // The copies are made on the render thread as they are first needed. The interface waits then.
        if (data.window) m_synced = connect(data.window, &QQuickWindow::afterSynchronizing, this, [this] { if (m_of && isVisible()) quiet(m_of); }, Qt::DirectConnection);
    }
    QQuickItem::itemChange(change, data);
}

void InStep::quiet(QQuickItem* item)
{
    if (item->isTextureProvider() && item->inherits("QQuickShaderEffectSource")) {
        const auto* provider = item->textureProvider();
        if (auto* copy = provider ? provider->texture() : nullptr; copy && copy->inherits("QSGLayer")) disconnect(copy, SIGNAL(updateRequested()), item, SLOT(update()));
    }
    for (auto* child : item->childItems()) quiet(child);
}

} // namespace kumori
