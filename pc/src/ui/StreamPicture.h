#pragma once

#include "app/Player.h"
#include "stream/media/Hardware.h"

#include <QQuickItem>

#include <memory>

namespace kumori {

class PictureFeed;
struct PictureLine;

// Draws the stream. The newest decoded picture goes on screen straight from the decoder's memory
// where the graphics driver allows it, and is copied up where it does not. The decoder wakes the
// render thread itself, so whatever the interface is busy with never holds a picture up.
class StreamPicture : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kumori::Player* player READ player WRITE setPlayer NOTIFY playerChanged)
    // The picture inside the item, without the black bars.
    Q_PROPERTY(QRectF picture READ picture NOTIFY pictureChanged)
    Q_PROPERTY(QSize streamSize READ streamSize NOTIFY pictureChanged)

public:
    explicit StreamPicture(QQuickItem* parent = nullptr);
    ~StreamPicture() override;

    Player* player() const { return m_player; }
    void setPlayer(Player* p);
    QRectF picture() const { return m_picture; }
    QSize streamSize() const { return m_streamSize; }

    // Fills in what the window is drawn with. Called on the render thread as soon as it is known.
    static Graphics describe(QQuickWindow* window);

signals:
    void playerChanged();
    void pictureChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
    void fit();

    Player* m_player = nullptr;
    std::shared_ptr<PictureFeed> m_feed;
    std::shared_ptr<PictureLine> m_line;
    QRectF m_picture;
    QSize m_streamSize;
    int m_failures = 0;
    bool m_hidden = false; // has been out of sight since it was last drawn
};

} // namespace kumori
