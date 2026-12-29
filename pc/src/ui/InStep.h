#pragma once

#include <QPointer>
#include <QQuickItem>

namespace kumori {

// Glass over the stream looks through small copies of it, and each copy asks the interface for
// another frame whenever the picture changes. That had every picture drawn twice, with the
// interface's thread taking part. The copies follow the picture on the render thread anyway, within
// the same frame, so what lies in `of` no longer asks.
//
// The same goes for every other copy: each step of the wandering background was drawn twice. So each
// `Under` keeps one of these for itself, as a property. It must not be an item inside the copy, or
// effects that read it take a copy of that copy first.
class InStep : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* of READ of WRITE setOf NOTIFY ofChanged)

public:
    using QQuickItem::QQuickItem;
    QQuickItem* of() const { return m_of; }
    void setOf(QQuickItem* item);
    // While the interface waits for the render thread.
    static void quiet(QQuickItem* item);

signals:
    void ofChanged();

protected:
    void componentComplete() override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
    void follow();
    void watch(QQuickWindow* window);

    QPointer<QQuickItem> m_of;
    QMetaObject::Connection m_synced, m_moved;
    QPointer<QObject> m_quieted; // by one that is kept by its copy, which is asked only once
};

} // namespace kumori
