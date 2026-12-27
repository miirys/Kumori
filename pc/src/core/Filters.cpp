#include "core/Filters.h"

#include "core/Settings.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

constexpr std::size_t MostProfiles = 24;
constexpr int LongestName = 32;    // letters
constexpr int LongestCode = 2000;  // far more than every filter there is needs

struct Slider {
    const char *id, *title;
    double from, to, rest, start;
    const char *unit = "%", *look = "";
};

struct Kind {
    int number; // what stands for it in a profile's text, so it is never given to another
    const char *id, *title;
    std::vector<Slider> sliders; // a new one goes at the end, for the same reason
};

const std::vector<Kind>& table()
{
    static const std::vector<Kind> kinds{
        {1, "sharpen", "Sharpen", {{"amount", "Intensity", 0, 100, 0, 50}, {"grain", "Ignore Film Grain", 0, 100, 0, 17}}},
        {2, "sharpenPlus", "Sharpen+", {{"amount", "Intensity", 0, 100, 0, 50}, {"texture", "Texture Details", 0, 100, 0, 25}}},
        {3, "details", "Details", {{"sharpen", "Sharpen", 0, 100, 0, 20}, {"clarity", "Clarity", -100, 100, 0, 35}, {"toning", "HDR Toning", -100, 100, 0, 20}, {"bloom", "Bloom", 0, 100, 0, 0}}},
        {4, "color", "Color", {{"tint", "Tint Color", 0, 360, 0, 30, "°", "hue"}, {"tintAmount", "Tint Intensity", 0, 100, 0, 0}, {"temperature", "Temperature", -100, 100, 0, 0}, {"vibrance", "Vibrance", -100, 100, 0, 25}}},
        {5, "brightness", "Brightness / Contrast", {{"exposure", "Exposure", -100, 100, 0, 0}, {"contrast", "Contrast", -100, 100, 0, 0}, {"highlights", "Highlights", -100, 100, 0, 0}, {"shadows", "Shadows", -100, 100, 0, 0}, {"gamma", "Gamma", -100, 100, 0, 0}}},
        {6, "night", "Night Mode", {{"amount", "Intensity", 0, 100, 0, 50}}},
        {7, "mono", "Black & White", {{"amount", "Intensity", 0, 100, 0, 100}}},
        {8, "colorblind", "Colorblind", {{"protan", "Protanopia", 0, 100, 0, 0}, {"deutan", "Deuteranopia", 0, 100, 0, 100}, {"tritan", "Tritanopia", 0, 100, 0, 0}}},
        {9, "vignette", "Vignette", {{"amount", "Intensity", 0, 100, 0, 40}, {"size", "Size", 0, 100, 50, 50}}},
        {10, "tilt", "Tilt-Shift", {{"blur", "Blur", 0, 100, 0, 60}, {"area", "Sharp Area", 0, 100, 30, 30}, {"place", "Position", -100, 100, 0, 0}}},
        {11, "film", "Old Film", {{"sepia", "Sepia", 0, 100, 0, 70}, {"grain", "Grain", 0, 100, 0, 40}}},
        {12, "letterbox", "Letterbox", {{"size", "Size", 0, 100, 0, 50}}},
    };
    return kinds;
}

const Kind* kind(const QString& id)
{
    for (const auto& k : table()) if (id == QLatin1String(k.id)) return &k;
    return nullptr;
}

const Kind* kind(int number)
{
    for (const auto& k : table()) if (k.number == number) return &k;
    return nullptr;
}

double fit(const Slider& s, double v) { return std::isfinite(v) ? std::clamp(std::round(v), s.from, s.to) : s.rest; }

QVariantMap begin(const Kind& k)
{
    QVariantMap out;
    for (const auto& s : k.sliders) out.insert(QLatin1String(s.id), s.start);
    return out;
}

// A name from somewhere else: one line, no marks that turn writing around, and not too long.
QString named(const QString& name)
{
    QString out;
    for (const QChar c : name.left(LongestCode)) {
        if (c.isSpace()) out += u' ';
        else if (c.category() != QChar::Other_Control && c != QChar::ReplacementCharacter && (c.category() != QChar::Other_Format || c == QChar(0x200d))) out += c;
    }
    out = out.simplified().left(LongestName);
    if (!out.isEmpty() && out.back().isHighSurrogate()) out.chop(1);
    return out.trimmed();
}

// Letters and digits only, none of them easily taken for another, so a chat app has nothing to turn
// into bold text or a link.
constexpr char Letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

QString spelled(const QByteArray& bytes)
{
    QString out;
    unsigned held = 0;
    int bits = 0;
    for (const char c : bytes) {
        held = (held << 8 | std::uint8_t(c)) & 0xffff;
        for (bits += 8; bits >= 5; bits -= 5) out += QLatin1Char(Letters[held >> (bits - 5) & 31]);
    }
    if (bits) out += QLatin1Char(Letters[held << (5 - bits) & 31]);
    return out;
}

// Nothing when a letter is not one of ours.
QByteArray read(QStringView text)
{
    QByteArray out;
    unsigned held = 0;
    int bits = 0;
    for (const QChar c : text) {
        const char* at = c.unicode() > 0 && c.unicode() < 128 ? std::strchr(Letters, c.toUpper().toLatin1()) : nullptr;
        if (!at) return {};
        held = (held << 5 | unsigned(at - Letters)) & 0xffff;
        if ((bits += 5) >= 8) out += char(held >> (bits -= 8) & 255);
    }
    return out;
}

QByteArray sum(const QByteArray& bytes) { return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).left(4); }

const QString Mark = u"KUMORI1-"_s;

} // namespace

Filters::Filters(Settings* settings, QObject* parent) : QObject(parent), m_settings(settings), m_later(new QTimer(this))
{
    m_later->setSingleShot(true);
    m_later->setInterval(400);
    connect(m_later, &QTimer::timeout, this, &Filters::write);
    if (auto* app = QCoreApplication::instance()) connect(app, &QCoreApplication::aboutToQuit, this, &Filters::write);

    const auto kept = QJsonDocument::fromJson(settings->value("filters").toByteArray()).object();
    m_on = kept[u"on"].toBool(true);
    for (const auto& p : kept[u"profiles"].toArray()) {
        if (m_profiles.size() == MostProfiles) break;
        Profile profile{unique(p[u"name"].toString()), {}};
        for (const auto& f : p[u"filters"].toArray()) {
            const Kind* k = kind(f[u"id"].toString());
            if (!k || std::any_of(profile.filters.begin(), profile.filters.end(), [&](const Filter& had) { return had.id == QLatin1String(k->id); })) continue;
            Filter filter{QLatin1String(k->id), f[u"on"].toBool(true), {}};
            for (const auto& s : k->sliders) filter.values.insert(QLatin1String(s.id), fit(s, f[u"values"][QLatin1String(s.id)].toDouble(s.rest)));
            profile.filters.push_back(std::move(filter));
        }
        m_profiles.push_back(std::move(profile));
    }
    while (kept.isEmpty() && m_profiles.size() < 3) m_profiles.push_back({unique({}), {}});
    if (m_profiles.empty()) m_profiles.push_back({unique({}), {}});
    m_profile = std::clamp(kept[u"profile"].toInt(), 0, int(m_profiles.size()) - 1);
}

Filters::~Filters() { write(); }

QVariantList Filters::kinds() const
{
    static const QVariantList out = [] {
        QVariantList all;
        for (const auto& k : table()) {
            QVariantList sliders;
            for (const auto& s : k.sliders) {
                QVariantMap one{{u"id"_s, QString::fromUtf8(s.id)}, {u"title"_s, QString::fromUtf8(s.title)}, {u"from"_s, s.from}, {u"to"_s, s.to}, {u"step"_s, 1.0}, {u"rest"_s, s.rest}, {u"start"_s, s.start}, {u"unit"_s, QString::fromUtf8(s.unit)}};
                if (*s.look) one.insert(u"look"_s, QString::fromUtf8(s.look));
                sliders << one;
            }
            all << QVariantMap{{u"id"_s, QString::fromUtf8(k.id)}, {u"title"_s, QString::fromUtf8(k.title)}, {u"sliders"_s, sliders}};
        }
        return all;
    }();
    return out;
}

QVariantList Filters::stack() const
{
    QVariantList out;
    for (const auto& f : m_profiles[std::size_t(m_profile)].filters) out << QVariantMap{{u"id"_s, f.id}, {u"title"_s, QString::fromUtf8(kind(f.id)->title)}, {u"on"_s, f.on}, {u"values"_s, f.values}};
    return out;
}

QStringList Filters::profiles() const
{
    QStringList out;
    for (const auto& p : m_profiles) out << p.name;
    return out;
}

void Filters::setOn(bool on)
{
    if (on == m_on) return;
    m_on = on;
    keep();
}

void Filters::setBare(bool bare)
{
    if (bare == m_bare) return;
    m_bare = bare;
    emit changed();
}

std::vector<Filters::Filter> Filters::active() const
{
    std::vector<Filter> out;
    if (m_on && !m_bare) std::ranges::copy_if(m_profiles[std::size_t(m_profile)].filters, std::back_inserter(out), &Filter::on);
    return out;
}

Filters::Filter* Filters::find(const QString& id)
{
    auto& list = m_profiles[std::size_t(m_profile)].filters;
    const auto at = std::ranges::find(list, id, &Filter::id);
    return at == list.end() ? nullptr : &*at;
}

void Filters::add(const QString& id)
{
    const Kind* k = kind(id);
    if (!k || find(id)) return;
    m_profiles[std::size_t(m_profile)].filters.push_back({id, true, begin(*k)});
    keep();
}

void Filters::remove(const QString& id)
{
    if (std::erase_if(m_profiles[std::size_t(m_profile)].filters, [&](const Filter& f) { return f.id == id; })) keep();
}

void Filters::setFilterOn(const QString& id, bool on)
{
    auto* f = find(id);
    if (!f || f->on == on) return;
    f->on = on;
    keep();
}

void Filters::set(const QString& id, const QString& slider, double value)
{
    auto* f = find(id);
    if (!f || !std::isfinite(value)) return;
    for (const auto& s : kind(id)->sliders) {
        if (slider != QLatin1String(s.id)) continue;
        const double v = fit(s, value);
        if (f->values.value(slider).toDouble() == v) return;
        f->values.insert(slider, v);
        keep();
        return;
    }
}

void Filters::reset(const QString& id)
{
    auto* f = find(id);
    if (!f) return;
    f->values = begin(*kind(id));
    keep();
}

void Filters::pick(int profile)
{
    if (profile < 0 || profile >= int(m_profiles.size()) || profile == m_profile) return;
    m_profile = profile;
    keep();
}

// The name as it can be used: cleaned, and with a number when another profile has it already.
QString Filters::unique(const QString& name, int except) const
{
    const auto taken = [&](const QString& n) {
        for (int i = 0; i < int(m_profiles.size()); ++i) if (i != except && m_profiles[std::size_t(i)].name.compare(n, Qt::CaseInsensitive) == 0) return true;
        return false;
    };
    const QString clean = named(name);
    if (!clean.isEmpty() && !taken(clean)) return clean;
    for (int n = clean.isEmpty() ? 1 : 2;; ++n) {
        const QString end = u" %1"_s.arg(n);
        QString start = clean.isEmpty() ? u"Profile"_s : clean.left(LongestName - int(end.size()));
        if (start.back().isHighSurrogate()) start.chop(1);
        if (!taken(start + end)) return start + end;
    }
}

int Filters::create(const QString& name)
{
    if (m_profiles.size() >= MostProfiles) return -1;
    m_profiles.push_back({unique(name), {}});
    m_profile = int(m_profiles.size()) - 1;
    keep();
    return m_profile;
}

void Filters::rename(int profile, const QString& name)
{
    if (profile < 0 || profile >= int(m_profiles.size()) || named(name).isEmpty()) return;
    m_profiles[std::size_t(profile)].name = unique(name, profile);
    keep();
}

void Filters::erase(int profile)
{
    if (profile < 0 || profile >= int(m_profiles.size()) || m_profiles.size() < 2) return;
    m_profiles.erase(m_profiles.begin() + profile);
    m_profile = std::clamp(m_profile > profile ? m_profile - 1 : m_profile, 0, int(m_profiles.size()) - 1);
    keep();
}

// ---- A profile as text ----
// After the mark: how long the name is, the name, then for each filter its number, whether it is on
// together with how many sliders it has, and their values in two bytes each. Four bytes of a
// checksum end it. A later Kumori may know more filters and more sliders, and both can be skipped.

QString Filters::code(int profile) const
{
    if (profile < 0 || profile >= int(m_profiles.size())) return {};
    const auto& p = m_profiles[std::size_t(profile)];
    const QByteArray name = p.name.toUtf8();
    QByteArray out;
    out += char(name.size());
    out += name;
    for (const auto& f : p.filters) {
        const Kind* k = kind(f.id);
        out += char(k->number);
        out += char(k->sliders.size() | (f.on ? 0x80 : 0));
        for (const auto& s : k->sliders) {
            const int v = f.values.value(QLatin1String(s.id)).toInt();
            out += char(v >> 8);
            out += char(v);
        }
    }
    return Mark + spelled(out + sum(out));
}

QString Filters::fromCode(const QString& text)
{
    if (text.size() > LongestCode || m_profiles.size() >= MostProfiles) return {};
    // Chat apps break lines and put quotes around things.
    QString line;
    for (const QChar c : text) if (!c.isSpace() && c.category() != QChar::Other_Format && !u"\"'`<>“”„‘’«»"_s.contains(c)) line += c;
    if (!line.startsWith(Mark, Qt::CaseInsensitive)) return {};
    const QByteArray all = read(QStringView(line).mid(Mark.size())), bytes = all.chopped(std::min<qsizetype>(4, all.size()));
    if (bytes.isEmpty() || all.last(4) != sum(bytes)) return {};

    const auto byte = [&](qsizetype i) { return int(std::uint8_t(bytes[i])); };
    qsizetype at = 1 + byte(0);
    if (at > bytes.size()) return {};
    Profile p{unique(QString::fromUtf8(bytes.sliced(1, at - 1))), {}};
    while (at < bytes.size()) {
        if (at + 2 > bytes.size()) return {};
        const Kind* k = kind(byte(at));
        const bool on = byte(at + 1) & 0x80;
        const std::size_t count = std::size_t(byte(at + 1) & 0x7f);
        at += 2;
        if (at + qsizetype(count) * 2 > bytes.size()) return {};
        if (k && std::ranges::find(p.filters, QLatin1String(k->id), &Filter::id) == p.filters.end()) {
            Filter f{QLatin1String(k->id), on, {}};
            for (std::size_t i = 0; i < k->sliders.size(); ++i) {
                const auto& s = k->sliders[i];
                const qsizetype here = at + qsizetype(i) * 2;
                f.values.insert(QLatin1String(s.id), i < count ? fit(s, std::int16_t(byte(here) << 8 | byte(here + 1))) : s.rest);
            }
            p.filters.push_back(std::move(f));
        }
        at += qsizetype(count) * 2;
    }
    m_profiles.push_back(std::move(p));
    m_profile = int(m_profiles.size()) - 1;
    keep();
    return m_profiles.back().name;
}

void Filters::copy(int profile) const
{
    if (const QString text = code(profile); !text.isEmpty()) QGuiApplication::clipboard()->setText(text);
}

QString Filters::paste() { return fromCode(QGuiApplication::clipboard()->text()); }

// ---- Keeping it ----

// A slider that is dragged changes hundreds of times. It is written down a moment after the first.
void Filters::keep()
{
    m_unwritten = true;
    if (!m_later->isActive()) m_later->start();
    emit changed();
}

void Filters::write()
{
    m_later->stop();
    if (!std::exchange(m_unwritten, false)) return;
    QJsonArray profiles;
    for (const auto& p : m_profiles) {
        QJsonArray filters;
        for (const auto& f : p.filters) filters << QJsonObject{{u"id"_s, f.id}, {u"on"_s, f.on}, {u"values"_s, QJsonObject::fromVariantMap(f.values)}};
        profiles << QJsonObject{{u"name"_s, p.name}, {u"filters"_s, filters}};
    }
    m_settings->keep("filters", QJsonDocument(QJsonObject{{u"on"_s, m_on}, {u"profile"_s, m_profile}, {u"profiles"_s, profiles}}).toJson(QJsonDocument::Compact));
}

} // namespace kumori
