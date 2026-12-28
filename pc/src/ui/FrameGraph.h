#pragma once

#include "app/Player.h"

#include <QPointer>
#include <QQuickItem>

namespace kumori {

// How evenly the game's pictures came to the screen over the last seconds, a bar for each quarter
// of one and as high as its longest step. It is filled in while a picture is being drawn, and never
// asks for another one itself.
class FrameGraph : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kumori::Player* player MEMBER m_player NOTIFY changed)
    Q_PROPERTY(qreal pixel MEMBER m_pixel NOTIFY changed) // the size of one of the window's

public:
    explicit FrameGraph(QQuickItem* parent = nullptr);

signals:
    void changed();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    QPointer<Player> m_player;
    qreal m_pixel = 1;
};

} // namespace kumori
