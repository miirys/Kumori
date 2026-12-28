#pragma once

#include "app/AdBreak.h"

#include <QQuickItem>

namespace kumori {

// The ad in the queue, whole and on black.
class AdPicture : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kumori::AdBreak* ads MEMBER m_ads WRITE setAds NOTIFY adsChanged)

public:
    explicit AdPicture(QQuickItem* parent = nullptr) : QQuickItem(parent) { setFlag(ItemHasContents); }
    void setAds(AdBreak* ads);

signals:
    void adsChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;

private:
    QPointer<AdBreak> m_ads;
    QImage m_last; // it stays while the page takes it away
};

} // namespace kumori
