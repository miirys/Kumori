#include "gfn/Models.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

QDateTime isoDate(const QString& s) { return s.isEmpty() ? QDateTime() : QDateTime::fromString(s, Qt::ISODateWithMs); }

static QString capitalized(const QString& word)
{
    return word.isEmpty() ? word : word.left(1).toUpper() + word.mid(1).toLower();
}

static QString capitalizedWords(const QString& text)
{
    QStringList out;
    for (const auto& w : text.split(u' ', Qt::SkipEmptyParts)) out << capitalized(w);
    return out.join(u' ');
}

QString Game::genreLabel(const QString& raw)
{
    static const QSet<QString> initials{u"RPG"_s, u"JRPG"_s, u"ARPG"_s, u"MMO"_s, u"MMORPG"_s, u"FPS"_s, u"TPS"_s, u"RTS"_s, u"MOBA"_s, u"VR"_s};
    static const QSet<QString> small{u"to"_s, u"and"_s, u"of"_s, u"the"_s};
    static const QRegularExpression gap(u"[_ ]+"_s);
    QStringList out;
    const auto words = raw.split(gap, Qt::SkipEmptyParts);
    for (int i = 0; i < words.size(); ++i) {
        const auto& w = words[i];
        if (initials.contains(w.toUpper())) out << w.toUpper();
        else if (i > 0 && small.contains(w.toLower())) out << w.toLower();
        else out << (w == w.toUpper() || w == w.toLower() ? capitalized(w) : w);
    }
    return out.join(u' ');
}

QString Game::sized(const QString& url, int width)
{
    if (!url.contains(u"img.nvidiagrid.net"_s)) return url;
    const auto cut = url.indexOf(u';');
    return (cut < 0 ? url : url.left(cut)) + u";f=webp;w=%1"_s.arg(width);
}

// The character an HTML code stands for, or nothing for one that is not known.
static QString character(const QString& code)
{
    static const QHash<QString, QString> named{
        {u"nbsp"_s, u" "_s}, {u"quot"_s, u"\""_s}, {u"apos"_s, u"\u2019"_s}, {u"lt"_s, u"<"_s}, {u"gt"_s, u">"_s}, {u"amp"_s, u"&"_s},
        {u"lsquo"_s, u"\u2018"_s}, {u"rsquo"_s, u"\u2019"_s}, {u"ldquo"_s, u"\u201C"_s}, {u"rdquo"_s, u"\u201D"_s},
        {u"ndash"_s, u"\u2013"_s}, {u"mdash"_s, u"\u2014"_s}, {u"hellip"_s, u"\u2026"_s},
        {u"trade"_s, u"\u2122"_s}, {u"reg"_s, u"\u00AE"_s}, {u"copy"_s, u"\u00A9"_s},
    };
    if (!code.startsWith(u'#')) return named.value(code);
    const bool hex = code.size() > 1 && code[1].toLower() == u'x';
    bool ok = false;
    const uint n = code.mid(hex ? 2 : 1).toUInt(&ok, hex ? 16 : 10);
    if (!ok || n < 32 || n > 0x10FFFF || (n >= 0xD800 && n < 0xE000)) return {};
    return n == 39 ? u"\u2019"_s : QString::fromUcs4(reinterpret_cast<const char32_t*>(&n), 1);
}

// Catalogue text without its tags and codes. A code that is not known stays as it came.
static QString plainText(QString s)
{
    static const QRegularExpression tags(u"<[^>]+>"_s), codes(u"&(#?\\w+);"_s);
    s.replace(tags, u" "_s);
    QString out;
    qsizetype from = 0;
    for (const auto& m : codes.globalMatch(s)) {
        const QString text = character(m.captured(1));
        if (text.isEmpty()) continue;
        out += QStringView(s).mid(from, m.capturedStart() - from);
        out += text;
        from = m.capturedEnd();
    }
    out += QStringView(s).mid(from);
    return out.simplified();
}

std::optional<Game> Game::from(const J& j)
{
    Game g;
    g.id = j["id"].string();
    g.title = j["title"].string();
    if (g.id.isEmpty() || g.title.isEmpty()) return std::nullopt;
    const J images = j["images"];
    const auto image = [&](int width, std::initializer_list<const char*> keys) -> QString {
        for (const char* k : keys) {
            const QString url = images[k].firstString().trimmed();
            if (!url.isEmpty()) return sized(url, width);
        }
        return {};
    };
    g.publisher = j["publisherName"].string();
    if (g.publisher.isEmpty()) g.publisher = j["developerName"].string();
    for (const auto& e : j["genres"].array()) {
        const auto s = e.string();
        if (s.isEmpty()) continue;
        g.genres << genreLabel(s);
        g.kinds << s.trimmed().toUpper().replace(u' ', u'_');
    }
    g.favorite = j["library"]["favorited"].isTrue();
    // The marquee is a strip only 620 lines high for most games, which the image server enlarges to
    // whatever is asked for. The hero has the shape of a screen, and every game has one.
    g.hero = image(3840, {"HERO_IMAGE", "MARQUEE_HERO_IMAGE", "SCREENSHOTS", "KEY_ART", "FEATURE_IMAGE"});
    g.boxArt = image(720, {"GAME_BOX_ART", "KEY_IMAGE"});
    g.banner = image(1280, {"TV_BANNER", "KEY_ART", "HERO_IMAGE", "FEATURE_IMAGE"});
    g.logo = image(640, {"GAME_LOGO"});
    for (const auto& s : images["SCREENSHOTS"].array()) {
        const QString url = s.string().trimmed();
        if (const QString shot = sized(url, 1280); !url.isEmpty() && g.screenshots.size() < 8 && !g.screenshots.contains(shot)) g.screenshots << shot;
    }
    for (const auto& v : j["variants"].array()) {
        Variant out;
        out.id = v["id"].string();
        if (out.id.isEmpty()) continue; // nothing to launch
        const J lib = v["gfn"]["library"];
        out.store = v["appStore"].string();
        out.url = v["storeUrl"].string();
        out.lastPlayed = isoDate(lib["lastPlayedDate"].string());
        out.selected = lib["selected"].isTrue();
        out.status = v["gfn"]["status"].string();
        const auto status = lib["status"].string();
        out.owned = status == u"MANUAL" || status == u"PLATFORM_SYNC" || status == u"IN_LIBRARY";
        g.variants << out;
    }
    g.summary = plainText(j["shortDescription"].string());
    return g;
}

QDateTime Game::lastPlayed() const
{
    QDateTime last;
    for (const auto& v : variants) {
        if (v.lastPlayed.isValid() && (!last.isValid() || v.lastPlayed > last)) last = v.lastPlayed;
    }
    return last;
}

const Variant* Game::launchVariant() const
{
    for (const auto& v : variants) if (v.selected) return &v;
    for (const auto& v : variants) if (v.owned) return &v;
    return variants.isEmpty() ? nullptr : &variants.first();
}

const Variant* Game::variant(const QString& wanted) const
{
    for (const auto& v : variants) if (v.id == wanted) return &v;
    return nullptr;
}

bool Game::matches(const QString& appId) const { return !appId.isEmpty() && (id == appId || variant(appId)); }

std::optional<ActiveSession> ActiveSession::from(const J& j, const QString& base)
{
    ActiveSession s;
    s.sessionId = j["sessionId"].string();
    s.status = static_cast<int>(j["status"].integer().value_or(0));
    if (s.sessionId.isEmpty() || s.status < 1 || s.status > 6) return std::nullopt;
    s.appId = j["sessionRequestData"]["appId"].string();
    s.streamingBase = base;
    for (const auto& c : j["connectionInfo"].array()) {
        if (c["usage"].integer() == 14) {
            s.serverHost = c["ip"].firstString();
            break;
        }
    }
    const QString control = j["sessionControlInfo"]["ip"].firstString();
    if (s.serverHost.isEmpty()) s.serverHost = control;
    else if (!control.isEmpty()) s.hosts << control;
    return s;
}

namespace stores {

static const QHash<QString, QString>& names()
{
    static const QHash<QString, QString> n{
        {u"STEAM"_s, u"Steam"_s}, {u"EPIC"_s, u"Epic Games Store"_s}, {u"EPIC_GAMES_STORE"_s, u"Epic Games Store"_s}, {u"EGS"_s, u"Epic Games Store"_s},
        {u"UPLAY"_s, u"Ubisoft Connect"_s}, {u"UBISOFT"_s, u"Ubisoft Connect"_s}, {u"UBISOFT_CONNECT"_s, u"Ubisoft Connect"_s},
        {u"ORIGIN"_s, u"EA app"_s}, {u"EA_APP"_s, u"EA app"_s}, {u"EA"_s, u"EA app"_s},
        {u"BATTLENET"_s, u"Battle.net"_s}, {u"BATTLE_NET"_s, u"Battle.net"_s},
        {u"XBOX"_s, u"Xbox"_s}, {u"MICROSOFT"_s, u"Xbox"_s}, {u"MICROSOFT_STORE"_s, u"Microsoft Store"_s},
        {u"GOG"_s, u"GOG"_s}, {u"HOYOPLAY"_s, u"HoYoPlay"_s}, {u"HOYOVERSE"_s, u"HoYoPlay"_s},
        {u"KURO"_s, u"Kuro Games"_s}, {u"KURO_GAMES"_s, u"Kuro Games"_s}, {u"KUROGAMES"_s, u"Kuro Games"_s}, {u"KURO_LAUNCHER"_s, u"Kuro Games"_s},
        {u"KUROGAMESLAUNCHER"_s, u"Kuro Games"_s}, {u"KURO_GAMES_LAUNCHER"_s, u"Kuro Games"_s},
        {u"ROCKSTAR"_s, u"Rockstar Games Launcher"_s}, {u"WARGAMING"_s, u"Wargaming Game Center"_s}, {u"GAIJIN"_s, u"Gaijin"_s},
        {u"BETHESDA"_s, u"Bethesda.net"_s}, {u"NEXON"_s, u"Nexon"_s}, {u"RIOT"_s, u"Riot Client"_s}, {u"RIOT_GAMES"_s, u"Riot Client"_s},
        {u"GAMEPASS"_s, u"PC Game Pass"_s}, {u"PC_GAME_PASS"_s, u"PC Game Pass"_s}, {u"GFN"_s, u"GeForce NOW"_s}, {u"FREE"_s, u"Free to play"_s},
    };
    return n;
}

QString label(const QString& code, const QString& publisher)
{
    const QString c = code.trimmed().toUpper();
    if (const auto it = names().find(c); it != names().end()) return *it;
    // A store named NONE or UNKNOWN is the publisher's own launcher. It is valid and launches.
    if (c.isEmpty() || c == u"NONE" || c == u"UNKNOWN" || c == u"OTHER") return publisher.isEmpty() ? u"Own launcher"_s : publisher + u" launcher"_s;
    return capitalizedWords(QString(c).replace(u'_', u' '));
}

QString shortLabel(const QString& code, const QString& publisher)
{
    static const QHash<QString, QString> known{
        {u"Epic Games Store"_s, u"Epic"_s}, {u"Ubisoft Connect"_s, u"Ubisoft"_s}, {u"Kuro Games"_s, u"Kuro"_s}, {u"Rockstar Games Launcher"_s, u"Rockstar"_s},
        {u"Wargaming Game Center"_s, u"Wargaming"_s}, {u"Riot Client"_s, u"Riot"_s}, {u"Microsoft Store"_s, u"Microsoft"_s},
        {u"PC Game Pass"_s, u"Game Pass"_s}, {u"EA app"_s, u"EA"_s}, {u"GeForce NOW"_s, u"GeForce NOW"_s}, {u"Free to play"_s, u"GeForce NOW"_s}, {u"Own launcher"_s, u"its own launcher"_s},
    };
    const QString full = label(code, publisher);
    if (const auto it = known.find(full); it != known.end()) return *it;
    // A known name of one word is short already, and keeps its own capitals.
    if (!full.contains(u' ') && std::ranges::find(names(), full) != names().end()) return full;
    static const QStringList filler{u"launcher"_s, u"games"_s, u"game"_s, u"store"_s, u"client"_s, u"center"_s, u"centre"_s, u"app"_s};
    for (const auto& word : QString(full).replace(u'_', u' ').split(u' ', Qt::SkipEmptyParts)) {
        // Words run together ("KUROGAMESLAUNCHER") lose the ones that only say it is a store.
        QString w = word;
        for (bool trimmed = true; trimmed;) {
            trimmed = false;
            for (const auto& f : filler) {
                if (w.size() > f.size() && w.endsWith(f, Qt::CaseInsensitive)) {
                    w.chop(f.size());
                    trimmed = true;
                }
            }
        }
        if (filler.contains(w.toLower())) continue;
        // Three letters or fewer are initials.
        return ((w.size() > 3 && w == w.toUpper()) || w == w.toLower() ? capitalized(w) : w).left(14);
    }
    return full;
}

} // namespace stores
} // namespace kumori
