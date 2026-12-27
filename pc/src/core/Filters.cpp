#include "core/Filters.h"

#include "core/Settings.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

QVariantMap slider(const QString& id, const QString& title, double from, double to, double rest, double start)
{
    return {{u"id"_s, id}, {u"title"_s, title}, {u"from"_s, from}, {u"to"_s, to}, {u"step"_s, 1.0}, {u"rest"_s, rest}, {u"start"_s, start}, {u"unit"_s, u"%"_s}};
}

const QVariantList& all()
{
    static const QVariantList kinds{
        QVariantMap{{u"id"_s, u"sharpen"_s}, {u"title"_s, u"Sharpen"_s}, {u"sliders"_s, QVariantList{slider(u"amount"_s, u"Intensity"_s, 0, 100, 0, 50), slider(u"grain"_s, u"Ignore Film Grain"_s, 0, 100, 0, 17)}}},
        QVariantMap{{u"id"_s, u"color"_s}, {u"title"_s, u"Color"_s}, {u"sliders"_s, QVariantList{slider(u"temperature"_s, u"Temperature"_s, -100, 100, 0, 0), slider(u"vibrance"_s, u"Vibrance"_s, -100, 100, 0, 25)}}},
    };
    return kinds;
}

QVariantMap kind(const QString& id)
{
    for (const auto& k : all()) if (k.toMap().value(u"id"_s) == id) return k.toMap();
    return {};
}

QVariantMap begin(const QString& id)
{
    QVariantMap out;
    const auto sliders = kind(id).value(u"sliders"_s).toList();
    for (const auto& s : sliders) out.insert(s.toMap().value(u"id"_s).toString(), s.toMap().value(u"start"_s));
    return out;
}

} // namespace

Filters::Filters(Settings* settings, QObject* parent) : QObject(parent), m_settings(settings), m_profiles{{u"Profile 1"_s, {}}} {}

QVariantList Filters::kinds() const { return all(); }

QVariantList Filters::stack() const
{
    QVariantList out;
    for (const auto& f : m_profiles[std::size_t(m_profile)].filters) out << QVariantMap{{u"id"_s, f.id}, {u"title"_s, kind(f.id).value(u"title"_s)}, {u"on"_s, f.on}, {u"values"_s, f.values}};
    return out;
}

QStringList Filters::profiles() const
{
    QStringList out;
    for (const auto& p : m_profiles) out << p.name;
    return out;
}

void Filters::setOn(bool on) { if (on != m_on) { m_on = on; keep(); } }
void Filters::setBare(bool bare) { if (bare != m_bare) { m_bare = bare; emit changed(); } }
std::vector<Filters::Filter> Filters::active() const { return m_on && !m_bare ? m_profiles[std::size_t(m_profile)].filters : std::vector<Filter>{}; }

Filters::Filter* Filters::find(const QString& id)
{
    auto& list = m_profiles[std::size_t(m_profile)].filters;
    const auto at = std::find_if(list.begin(), list.end(), [&](const Filter& f) { return f.id == id; });
    return at == list.end() ? nullptr : &*at;
}

void Filters::add(const QString& id)
{
    if (find(id) || kind(id).isEmpty()) return;
    m_profiles[std::size_t(m_profile)].filters.push_back({id, true, begin(id)});
    keep();
}

void Filters::remove(const QString& id) { std::erase_if(m_profiles[std::size_t(m_profile)].filters, [&](const Filter& f) { return f.id == id; }); keep(); }
void Filters::setFilterOn(const QString& id, bool on) { if (auto* f = find(id)) { f->on = on; keep(); } }
void Filters::set(const QString& id, const QString& slider, double value) { if (auto* f = find(id)) { f->values.insert(slider, value); keep(); } }
void Filters::reset(const QString& id) { if (auto* f = find(id)) { f->values = begin(id); keep(); } }
void Filters::pick(int profile) { if (profile >= 0 && profile < int(m_profiles.size())) { m_profile = profile; keep(); } }

int Filters::create(const QString& name)
{
    m_profiles.push_back({name.isEmpty() ? u"Profile %1"_s.arg(m_profiles.size() + 1) : name, {}});
    m_profile = int(m_profiles.size()) - 1;
    keep();
    return m_profile;
}

void Filters::rename(int profile, const QString& name) { if (profile >= 0 && profile < int(m_profiles.size()) && !name.trimmed().isEmpty()) { m_profiles[std::size_t(profile)].name = name.trimmed(); keep(); } }

void Filters::erase(int profile)
{
    if (profile < 0 || profile >= int(m_profiles.size()) || m_profiles.size() < 2) return;
    m_profiles.erase(m_profiles.begin() + profile);
    m_profile = std::clamp(m_profile > profile ? m_profile - 1 : m_profile, 0, int(m_profiles.size()) - 1);
    keep();
}

QString Filters::code(int profile) const { return profile >= 0 && profile < int(m_profiles.size()) ? u"KUMORI:"_s + m_profiles[std::size_t(profile)].name : QString(); }

QString Filters::fromCode(const QString& text)
{
    if (!text.startsWith(u"KUMORI:"_s)) return {};
    create(text.mid(7));
    return m_profiles.back().name;
}

void Filters::copy(int profile) const { QGuiApplication::clipboard()->setText(code(profile)); }
QString Filters::paste() { return fromCode(QGuiApplication::clipboard()->text()); }
void Filters::keep() { emit changed(); }

} // namespace kumori
