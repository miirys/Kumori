#include "core/Settings.h"

#include <QCoreApplication>
#include <QUuid>

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

Settings::Settings(QObject* parent) : QObject(parent), m_store(QSettings::IniFormat, QSettings::UserScope, u"kumori"_s, u"kumori"_s)
{
    connect(this, &Settings::modeChanged, this, &Settings::changed);
    connect(this, &Settings::changed, this, &Settings::streamModeChanged);
    m_later.setSingleShot(true);
    m_later.setInterval(1200);
    connect(&m_later, &QTimer::timeout, this, &Settings::write);
    m_store.remove(u"waysUseless"_s); // 2.2.0 kept it, and nothing reads it any more
    if (auto* app = QCoreApplication::instance()) connect(app, &QCoreApplication::aboutToQuit, this, &Settings::write);
}

void Settings::set(const char* key, const QVariant& v, bool mode)
{
    if (value(key) == v) return;
    later(QLatin1String(key), v);
    if (mode) emit modeChanged();
    else emit changed();
}

void Settings::later(const QString& key, const QVariant& v)
{
    m_fresh.insert(key, v);
    m_later.start();
}

void Settings::write()
{
    m_later.stop();
    for (const auto& [key, v] : m_fresh.asKeyValueRange()) m_store.setValue(key, v);
    m_fresh.clear();
}

QVariant Settings::look(const QString& key, const QVariant& fallback) const
{
    const auto it = m_fresh.constFind(key);
    return it != m_fresh.cend() ? *it : m_store.value(key, fallback);
}

void Settings::cycleStats()
{
    const QString now = stats();
    setStats(now == u"off" ? u"compact"_s : now == u"compact" ? u"detailed"_s : u"off"_s);
}

const Variant* Settings::variantFor(const Game& g) const
{
    const QString picked = look(u"stores/"_s + g.id).toString();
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

QUrl Settings::storePage(const Game& g) const
{
    const Variant* v = variantFor(g);
    const QUrl url(v ? v->url : QString(), QUrl::StrictMode);
    return url.scheme() == u"https" && !url.host().isEmpty() ? url : QUrl();
}

QString Settings::standing(const Game& g) const
{
    const Variant* v = variantFor(g);
    if (v && v->status == u"PATCHING") return u"Being updated"_s;
    if (v && v->status == u"SERVER_MAINTENANCE") return u"Down for maintenance"_s;
    return {};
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
    later(u"stores/"_s + g.id, g.variants[(i + 1) % g.variants.size()].id);
    ++m_storeRevision;
    emit changed();
}

DlssOverrides Settings::dlss() const
{
    const auto pick = [](const QString& v, std::initializer_list<std::pair<const char*, int>> table) {
        for (const auto& [k, n] : table) if (v == QLatin1String(k)) return n;
        return 0;
    };
    const auto model = [](const QString& v) { return v == u"recommended" ? 1 : v.size() == 1 ? v[0].unicode() - u'a' + 2 : 0; };
    DlssOverrides d;
    d.srMode = pick(dlssQuality(), {{"dlaa", 5}, {"quality", 3}, {"balanced", 2}, {"performance", 1}, {"ultra", 4}, {"custom", 6}});
    d.srScale = dlssScale();
    d.srModel = model(dlssModel());
    d.rrModel = model(dlssRays());
    d.fgModel = model(dlssFramesModel());
    d.fgMultiplier = pick(dlssFrames(), {{"x3", 3}, {"x4", 4}, {"x5", 5}, {"x6", 6}});
    // Neither does anything while the model is left to the game, so it gets the recommended one.
    if (d.srModel == 0 && d.srMode != 0) d.srModel = 1;
    if (d.fgModel == 0 && d.fgMultiplier != 0) d.fgModel = 1;
    return d;
}

// With ray reconstruction it is that model which scales the picture up, so it needs one as well.
void Settings::setDlssQuality(const QString& v)
{
    set("dlssQuality", v);
    if (v == u"game") return;
    if (dlssModel() == u"game") setDlssModel(u"recommended"_s);
    if (dlssRays() == u"game") setDlssRays(u"recommended"_s);
}

void Settings::setDlssFramesModel(const QString& v)
{
    set("dlssFramesModel", v);
    if (v == u"game" || dlssFrames() == u"game") set("dlssFrames", u"game"_s);
}

void Settings::setDlssFrames(const QString& v)
{
    const QString model = dlssFramesModel(); // which an older setting may still stand for
    set("dlssFramesModel", v != u"game" && model == u"game" ? u"recommended"_s : model);
    set("dlssFrames", v);
}

// ---- Modes and profiles ----

QVariantMap Settings::stream() const
{
    return {{u"lines"_s, lines()}, {u"fps"_s, fps()}, {u"bitrate"_s, bitrate()}, {u"codec"_s, codec()}, {u"upscaling"_s, upscaling()}, {u"hudSharpness"_s, hudSharpness()}, {u"hdr"_s, hdr()}, {u"reflex"_s, reflex()}};
}

// As written down, where a number may have become text, and from before there was HDR has none.
static bool alike(const QVariantMap& a, const QVariantMap& b)
{
    const auto keys = a.keys();
    return std::ranges::all_of(keys, [&](const QString& k) { return a[k].toString() == b.value(k, false).toString(); });
}

QString Settings::streamMode() const
{
    return alike(stream(), value("streamModeValues").toMap()) ? value("streamMode").toString() : QString();
}

void Settings::useStream(const QString& name, const QVariantMap& values)
{
    if (streamMode().isEmpty()) later(u"streamCustom"_s, stream());
    setBitrate(values[u"bitrate"_s].toInt());
    setCodec(values[u"codec"_s].toString());
    setUpscaling(values[u"upscaling"_s].toString());
    setHudSharpness(values[u"hudSharpness"_s].toBool());
    setHdr(values[u"hdr"_s].toBool());
    setReflex(values[u"reflex"_s].toBool());
    setLines(values[u"lines"_s].toInt());
    setFps(values[u"fps"_s].toInt());
    later(u"streamMode"_s, name);
    later(u"streamModeValues"_s, stream());
    emit streamModeChanged();
}

void Settings::useProfile(const QString& name)
{
    const auto all = value("streamProfiles").toMap();
    if (all.contains(name)) useStream(u"saved/"_s + name, all[name].toMap());
}

void Settings::saveProfile(const QString& text)
{
    const QString name = text.simplified();
    if (name.isEmpty()) return;
    auto all = value("streamProfiles").toMap();
    all[name] = stream();
    later(u"streamProfiles"_s, all);
    later(u"streamMode"_s, u"saved/"_s + name);
    later(u"streamModeValues"_s, stream());
    emit streamModeChanged();
}

// What it was set to stays, only without a name.
void Settings::deleteProfile(const QString& name)
{
    auto all = value("streamProfiles").toMap();
    all.remove(name);
    later(u"streamProfiles"_s, all);
    if (value("streamMode").toString() == u"saved/"_s + name) later(u"streamMode"_s, QString());
    emit streamModeChanged();
}

void Settings::useCustom()
{
    if (!hasCustom() || streamMode().isEmpty()) return;
    useStream({}, value("streamCustom").toMap());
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
