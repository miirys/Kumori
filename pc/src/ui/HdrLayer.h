#pragma once

#include <QPointer>
#include <QQuickItem>

namespace kumori {

// The effect of a layer that holds what lies over a stream in HDR, and turns it into HDR10 on its way
// into the window. While the picture itself fades or moves all of the window is in it, with room for
// light brighter than white. The render thread decides for each frame, by whether an HDR picture is
// in it.
class HdrLayer : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* source MEMBER m_source NOTIFY sourceChanged)
    // What the layer has of the item, where that is not all of it.
    Q_PROPERTY(QRectF part MEMBER m_part NOTIFY partChanged)

public:
    explicit HdrLayer(QQuickItem* parent = nullptr);

signals:
    void sourceChanged();
    void partChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    QPointer<QQuickItem> m_source;
    QRectF m_part;
};

} // namespace kumori
