#pragma once

#include "app/Player.h"
#include "core/Filters.h"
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
    // Scales with a finer curve than the graphics card's own, where the picture is not shown dot for dot.
    Q_PROPERTY(bool fine READ fine WRITE setFine NOTIFY treatmentChanged)
    // Colour that keeps to the edges of what it belongs to. It takes a quarter of a millisecond on a
    // small chip, so one that cannot keep up goes without.
    Q_PROPERTY(bool close READ close WRITE setClose NOTIFY treatmentChanged)
    // How much crisper than it came the picture is drawn, from 0 to 1.
    Q_PROPERTY(double crisp READ crisp WRITE setCrisp NOTIFY treatmentChanged)
    // What else is done to it on the way to the screen.
    Q_PROPERTY(kumori::Filters* filters MEMBER m_filters WRITE setFilters NOTIFY treatmentChanged)
    // How round the picture's corners are, in the item's own points, for when it does not fill the window.
    Q_PROPERTY(double corner MEMBER m_corner WRITE setCorner NOTIFY treatmentChanged)
    // Whatever else shows is in an HdrLayer, so a picture in HDR may take the window with it. It goes
    // out as it came then. In copies, and without this, it has the colours other windows have.
    Q_PROPERTY(bool hdr MEMBER m_hdr WRITE setHdr NOTIFY treatmentChanged)

public:
    explicit StreamPicture(QQuickItem* parent = nullptr);
    ~StreamPicture() override;

    Player* player() const { return m_player; }
    void setPlayer(Player* p);
    QRectF picture() const { return m_picture; }
    QSize streamSize() const { return m_streamSize; }
    bool fine() const { return m_fine; }
    void setFine(bool on);
    bool close() const { return m_close; }
    void setClose(bool on);
    double crisp() const { return m_crisp; }
    void setCrisp(double amount);
    void setFilters(Filters* filters);
    void setCorner(double radius);
    void setHdr(bool on);
    // Has what filters need made ready, the first time it is called.
    Q_INVOKABLE void warm();

    // Fills in what the window is drawn with. Called on the render thread as soon as it is known.
    static Graphics describe(QQuickWindow* window);

signals:
    void playerChanged();
    void pictureChanged();
    void treatmentChanged();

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
    bool m_fine = false;
    bool m_close = true;
    double m_crisp = 0;
    Filters* m_filters = nullptr;
    double m_corner = 0;
    bool m_hdr = false;
    QThread* m_hurried = nullptr; // the thread that draws the window, once it goes ahead of others
    bool m_warm = false; // what filters need has been made ready
    QMetaObject::Connection m_shown;
    bool m_hidden = false; // has been out of sight since it was last drawn
};

} // namespace kumori
