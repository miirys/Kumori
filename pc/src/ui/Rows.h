#pragma once

#include <QPointer>
#include <QQuickItem>

#include <vector>

namespace kumori {

// Where the rows of a list are, for the highlight that glides over them. As a binding it was worked out
// again for each thing that moved, several times in a frame, which was more than half of what the
// interface did while the in-game menu changed pages. Here it is looked at once for each frame, after
// everything has moved, and only while someone points at the list.
class Rows : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* of MEMBER m_of NOTIFY ofChanged)
    Q_PROPERTY(bool watched READ watched WRITE setWatched NOTIFY watchedChanged)
    // About the row last asked for: how far off it is, less than 0 on it, and whether there are rows on both sides.
    Q_PROPERTY(double off MEMBER m_off CONSTANT)
    Q_PROPERTY(bool between MEMBER m_between CONSTANT)

public:
    using QObject::QObject;
    bool watched() const { return m_watched; }
    void setWatched(bool on);
    // The nearest to a point in `of`. The one it is on now is held a little longer, or alone counts.
    Q_INVOKABLE QQuickItem* nearest(double x, double y, QQuickItem* now, bool nowAlone);

signals:
    void ofChanged();
    void watchedChanged();
    void moved();

private:
    struct Row {
        QQuickItem* item; // only for comparing, until it has been looked for again
        double left, top, right, bottom;
        bool operator==(const Row&) const = default;
    };
    static void gather(const QQuickItem* in, double x, double y, double end, std::vector<Row>& out);
    void look();

    QPointer<QQuickItem> m_of;
    QMetaObject::Connection m_frame;
    std::vector<Row> m_rows;
    bool m_watched = false, m_between = false;
    double m_off = 0;
};

} // namespace kumori
