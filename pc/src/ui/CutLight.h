#pragma once

#include <QPointer>
#include <QQuickItem>

namespace kumori {

// The effect of a layer that holds a few letters: the light on them, as in cut.frag. While it `wanders`
// it goes on a little with every frame that is drawn anyway, on the render thread. It never asks for a
// frame itself, so over a picture that stands still it stands still too, and it goes on from there.
class CutLight : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* source MEMBER m_source NOTIFY sourceChanged)
    Q_PROPERTY(double light MEMBER m_light NOTIFY lightChanged)
    Q_PROPERTY(bool wanders MEMBER m_wanders NOTIFY wandersChanged)

public:
    explicit CutLight(QQuickItem* parent = nullptr);

signals:
    void sourceChanged();
    void lightChanged();
    void wandersChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    QPointer<QQuickItem> m_source;
    double m_light = 1;
    bool m_wanders = false;
};

} // namespace kumori
