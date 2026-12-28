#pragma once

#include <QPointer>
#include <QQuickItem>

namespace kumori {

// Glass over the stream looks through small copies of it, and each copy asks the interface for
// another frame whenever the picture changes. That had every picture drawn twice, with the
// interface's thread taking part. The copies follow the picture on the render thread anyway, within
// the same frame, so what lies in `of` no longer asks.
class InStep : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* of MEMBER m_of NOTIFY ofChanged)

public:
    using QQuickItem::QQuickItem;
    // While the interface waits for the render thread.
    static void quiet(QQuickItem* item);

signals:
    void ofChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
    QPointer<QQuickItem> m_of;
    QMetaObject::Connection m_synced;
};

} // namespace kumori
