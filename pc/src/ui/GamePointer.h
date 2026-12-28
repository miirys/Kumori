#pragma once

#include <QImage>
#include <QQuickItem>

namespace kumori {

// The pointer while a controller moves it. The window's own belongs to the mouse, so this one is part
// of the picture. It places itself.
class GamePointer : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool up READ up NOTIFY upChanged)

public:
    explicit GamePointer(QQuickItem* parent = nullptr);

    bool up() const { return !m_picture.isNull(); }

signals:
    void upChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;

private:
    void show(QPointF at, const QImage& picture, QPoint hotspot);

    QImage m_picture;
    bool m_fresh = false;
};

} // namespace kumori
