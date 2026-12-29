#include "ui/InStep.h"

#include <QQuickWindow>
#include <QSGTexture>
#include <QSGTextureProvider>

namespace kumori {

void InStep::setOf(QQuickItem* item)
{
    if (item == m_of) return;
    m_of = item;
    emit ofChanged();
    if (isComponentComplete()) follow();
}

void InStep::componentComplete()
{
    QQuickItem::componentComplete();
    follow();
}

// One that lies nowhere itself goes by the window of its copy.
void InStep::follow()
{
    if (parentItem()) return;
    disconnect(m_moved);
    if (m_of) m_moved = connect(m_of, &QQuickItem::windowChanged, this, &InStep::watch);
    watch(m_of ? m_of->window() : nullptr);
}

void InStep::itemChange(ItemChange change, const ItemChangeData& data)
{
    if (change == ItemSceneChange) watch(data.window);
    QQuickItem::itemChange(change, data);
}

void InStep::watch(QQuickWindow* window)
{
    disconnect(m_synced);
    if (!window) return;
    // The copies are made on the render thread as they are first needed. The interface waits then.
    m_synced = connect(window, &QQuickWindow::afterSynchronizing, this, [this] {
        if (!m_of) return;
        if (parentItem()) { if (isVisible()) quiet(m_of); return; }
        const auto* provider = m_of->isTextureProvider() ? m_of->textureProvider() : nullptr;
        QObject* copy = provider ? provider->texture() : nullptr;
        if (!copy || copy == m_quieted) return;
        quiet(m_of);
        m_quieted = copy;
    }, Qt::DirectConnection);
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
