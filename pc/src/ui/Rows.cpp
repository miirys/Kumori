#include "ui/Rows.h"

#include <QQuickWindow>

#include <algorithm>
#include <limits>

namespace kumori {

static constexpr double Far = std::numeric_limits<double>::infinity();

void Rows::setWatched(bool on)
{
    if (on == m_watched) return;
    m_watched = on;
    disconnect(m_frame);
    if (on && m_of && m_of->window()) m_frame = connect(m_of->window(), &QQuickWindow::afterAnimating, this, &Rows::look);
    emit watchedChanged();
    look();
}

// Every row inside `in` and where it is. What a fold hides of them does not count.
void Rows::gather(const QQuickItem* in, double x, double y, double end, std::vector<Row>& out)
{
    for (QQuickItem* c : in->childItems()) {
        if (!c->isVisible() || !c->isEnabled()) continue;
        const QVariant glides = c->property("glides");
        if (glides.isValid() && !glides.toBool()) continue; // says itself that it is no row
        if (c->property("marks").toBool()) continue; // one that scrolls has its own
        const double top = y + c->y(), bottom = std::min(end, top + c->height());
        if (!glides.isValid()) gather(c, x + c->x(), top, c->clip() ? bottom : end, out);
        else if (c->width() > 0 && bottom > top) out.push_back({c, x + c->x(), top, x + c->x() + c->width(), bottom});
    }
}

void Rows::look()
{
    std::vector<Row> now;
    if (m_watched && m_of) gather(m_of, 0, 0, Far, now);
    if (now == m_rows) return;
    m_rows = std::move(now);
    emit moved();
}

QQuickItem* Rows::nearest(double x, double y, QQuickItem* now, bool nowAlone)
{
    // One of them may have gone since the last frame.
    std::vector<Row> rows;
    if (m_watched && m_of) gather(m_of, 0, 0, Far, rows);
    m_rows = rows;
    QQuickItem* best = nullptr;
    bool above = false, below = false;
    m_off = Far;
    for (const Row& r : rows) {
        above = above || r.top <= y;
        below = below || r.bottom > y;
        if (nowAlone && r.item != now) continue;
        const double off = std::max({0.0, r.top - y, y - r.bottom + 1}) + std::max({0.0, r.left - x, x - r.right + 1});
        // Halfway between two it does not waver, but a row the pointer is on has it at once.
        const double far = off <= 0 ? -1 : r.item == now ? std::max(0.0, off - 8) : off;
        if (far < m_off) m_off = far, best = r.item;
    }
    m_between = above && below;
    return best;
}

} // namespace kumori
