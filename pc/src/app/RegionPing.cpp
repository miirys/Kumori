#include "app/RegionPing.h"

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

QVariantList RegionPing::rows() const
{
    auto sorted = m_rows;
    std::ranges::stable_sort(sorted, [](const Row& a, const Row& b) {
        if ((a.ms >= 0) != (b.ms >= 0)) return a.ms >= 0;
        return a.ms >= 0 ? a.ms < b.ms : a.name < b.name;
    });
    QVariantList out;
    for (const auto& r : sorted) out << QVariantMap{{u"name"_s, r.name}, {u"ms"_s, r.ms}};
    return out;
}

QString RegionPing::nearest() const
{
    const Row* best = nullptr;
    for (const auto& r : m_rows) if (r.ms >= 0 && (!best || r.ms < best->ms)) best = &r;
    return best ? best->url : QString();
}

double RegionPing::msOf(const QString& name) const
{
    const auto it = std::ranges::find(m_rows, name, &Row::name);
    return it == m_rows.end() ? -1 : it->ms;
}

void RegionPing::run(const QVariantList& regions)
{
    ++m_run;
    m_rows.clear();
    for (const auto& r : regions) m_rows << Row{r.toMap().value(u"name"_s).toString(), r.toMap().value(u"url"_s).toString()};
    m_left = int(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i) ask(m_run, i);
    emit changed();
}

void RegionPing::ask(int run, int i)
{
    if (!m_net) m_net = new QNetworkAccessManager(this);
    QString base = m_rows[i].url;
    if (!base.endsWith(u'/')) base += u'/';
    QNetworkRequest q(QUrl(base + u"v2/serverInfo"_s));
    q.setTransferTimeout(m_rows[i].tries ? 1500 : 4000); // once connected, a slower answer says nothing
    auto* reply = m_net->get(q);
    QElapsedTimer clock;
    clock.start();
    connect(reply, &QNetworkReply::finished, this, [this, reply, clock, run, i] {
        reply->deleteLater();
        if (run != m_run) return;
        auto& row = m_rows[i];
        const double ms = double(clock.nsecsElapsed()) / 1e6;
        const bool answered = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid();
        ++row.tries;
        // The first answer pays for the connection; the best of the later ones is the distance.
        if (answered && row.tries > 1 && (row.ms < 0 || ms < row.ms)) row.ms = ms;
        // One answer that got lost does not make a location unreachable that has answered before.
        if (row.tries < 4 && (answered || (row.tries > 1 && row.ms < 0))) return ask(run, i);
        if (row.ms < 0) row.ms = -1;
        --m_left;
        emit changed();
    });
}

} // namespace kumori
