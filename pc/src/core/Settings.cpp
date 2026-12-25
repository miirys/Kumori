#include "core/Settings.h"

#include <QUuid>

namespace kumori {

using namespace Qt::StringLiterals;

Settings::Settings(QObject* parent) : QObject(parent), m_store(QSettings::IniFormat, QSettings::UserScope, u"kumori"_s, u"kumori"_s)
{
    connect(this, &Settings::modeChanged, this, &Settings::changed);
}

void Settings::set(const char* key, const QVariant& v, bool mode)
{
    if (m_store.value(QLatin1String(key)) == v) return;
    m_store.setValue(QLatin1String(key), v);
    if (mode) emit modeChanged();
    else emit changed();
}

void Settings::cycleStats()
{
    const QString now = stats();
    setStats(now == u"off" ? u"compact"_s : now == u"compact" ? u"detailed"_s : u"off"_s);
}

const Variant* Settings::variantFor(const Game& g) const
{
    const QString picked = m_store.value(u"stores/"_s + g.id).toString();
    if (const Variant* v = picked.isEmpty() ? nullptr : g.variant(picked)) return v;
    return g.launchVariant();
}

QString Settings::storeName(const Game& g) const
{
    const Variant* v = variantFor(g);
    return v ? stores::label(v->store, g.publisher) : QString();
}

QString Settings::storeShortName(const Game& g) const
{
    const Variant* v = variantFor(g);
    return v ? stores::shortLabel(v->store, g.publisher) : QString();
}

QString Settings::storeLine(const Game& g) const
{
    const QString chosen = storeName(g);
    QStringList others;
    for (const auto& v : g.variants) {
        const QString name = stores::label(v.store, g.publisher);
        if (name != chosen && !others.contains(name)) others << name;
    }
    others.sort();
    return others.isEmpty() ? chosen : u"%1, also %2"_s.arg(chosen, others.join(u", "_s));
}

void Settings::cycleStore(const Game& g)
{
    if (g.variants.size() < 2) return;
    const Variant* now = variantFor(g);
    int i = 0;
    while (i < g.variants.size() && &g.variants[i] != now) ++i;
    m_store.setValue(u"stores/"_s + g.id, g.variants[(i + 1) % g.variants.size()].id);
    ++m_storeRevision;
    emit changed();
}

DlssOverrides Settings::dlss() const
{
    const auto pick = [](const QString& v, std::initializer_list<std::pair<const char*, int>> table) {
        for (const auto& [k, n] : table) if (v == QLatin1String(k)) return n;
        return 0;
    };
    DlssOverrides d;
    d.srMode = pick(dlssQuality(), {{"dlaa", 5}, {"quality", 3}, {"balanced", 2}, {"performance", 1}, {"ultra", 4}});
    d.srModel = pick(dlssModel(), {{"recommended", 1}, {"k", 12}, {"l", 13}, {"m", 14}});
    // A quality mode needs a model, so it gets the recommended one.
    if (d.srModel == 0 && d.srMode != 0) d.srModel = 1;
    d.rrModel = dlssRays() ? 1 : 0;
    d.fgModel = dlssFrames() == u"game" ? 0 : 1;
    d.fgMultiplier = pick(dlssFrames(), {{"x3", 3}, {"x4", 4}});
    return d;
}

int Settings::audioChannels(int carried) const
{
    const QString a = audioLayout();
    const int most = carried >= 8 ? 8 : carried >= 6 ? 6 : 2;
    if (a == u"stereo") return 2;
    if (a == u"5.1") return std::min(6, most);
    return most;
}

QString Settings::stableId(const char* key)
{
    QString id = value(key).toString();
    if (id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        keep(key, id);
    }
    return id;
}

} // namespace kumori
