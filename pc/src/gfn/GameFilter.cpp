#include "gfn/GameFilter.h"

#include <QHash>
#include <QJsonArray>

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

static const QString freeToPlay = u"FREE_TO_PLAY"_s;

QString GameFilter::storeOf(const QString& code)
{
    const QString c = code.trimmed().toUpper();
    return c.isEmpty() || c == u"NONE" || c == u"UNKNOWN" ? u"OTHER"_s : c;
}

QString GameFilter::storeName(const QString& store) { return store == u"OTHER" ? u"Other"_s : stores::label(store); }

QString GameFilter::genreName(const QString& genre)
{
    static const QHash<QString, QString> known{
        {u"MASSIVELY_MULTIPLAYER_ONLINE"_s, u"MMO"_s}, {u"MULTIPLAYER_ONLINE_BATTLE_ARENA"_s, u"MOBA"_s},
        {u"FIRST_PERSON_SHOOTER"_s, u"First-person shooter"_s}, {u"ROLE_PLAYING"_s, u"Role-playing"_s},
    };
    if (const auto it = known.find(genre); it != known.end()) return *it;
    return Game::genreLabel(genre);
}

const QStringList& GameFilter::allStores()
{
    static const QStringList all{u"STEAM"_s, u"EPIC"_s, u"XBOX"_s, u"UPLAY"_s, u"EA_APP"_s, u"BATTLENET"_s, u"GOG"_s, u"GAIJIN"_s, u"OTHER"_s};
    return all;
}

const QStringList& GameFilter::allGenres()
{
    static const QStringList all{u"ACTION"_s, u"ADVENTURE"_s, u"ARCADE"_s, u"CASUAL"_s, u"FAMILY"_s, u"FIGHTING"_s, u"FIRST_PERSON_SHOOTER"_s, u"INDIE"_s,
        u"MASSIVELY_MULTIPLAYER_ONLINE"_s, u"MULTIPLAYER_ONLINE_BATTLE_ARENA"_s, u"PLATFORMER"_s, u"PUZZLE"_s, u"RACING"_s, u"ROLE_PLAYING"_s, u"SIMULATION"_s, u"SPORTS"_s, u"STRATEGY"_s};
    return all;
}

bool GameFilter::lets(const Game& g) const
{
    if (free && !g.kinds.contains(freeToPlay)) return false;
    if (favorite && !g.favorite) return false;
    if (unplayed && g.lastPlayed().isValid()) return false;
    const bool has = std::ranges::any_of(g.variants, &Variant::owned);
    if (owned && !has) return false;
    if (!stores.isEmpty() && std::ranges::none_of(g.variants, [&](const Variant& v) { return (v.owned || !has) && stores.contains(storeOf(v.store)); })) return false;
    return std::ranges::all_of(genres, [&](const QString& k) { return g.kinds.contains(k); });
}

QJsonObject GameFilter::fields() const
{
    QJsonObject out, variants, gfn;
    QJsonArray kinds = QJsonArray::fromStringList(genres);
    if (free) kinds.prepend(freeToPlay);
    if (!kinds.isEmpty()) out[u"genres"_s] = QJsonObject{{u"hasAll"_s, kinds}};
    if (!stores.isEmpty()) {
        QJsonArray codes;
        for (const auto& s : stores) codes << (s == u"OTHER" ? u"NONE"_s : s);
        variants[u"appStore"_s] = QJsonObject{{u"in"_s, codes}};
    }
    if (owned) gfn[u"library"_s] = QJsonObject{{u"status"_s, QJsonObject{{u"notEquals"_s, u"NOT_OWNED"_s}}}};
    if (rays) gfn[u"features"_s] = QJsonObject{{u"hasAll"_s, QJsonArray{QJsonObject{{u"key"_s, u"RTX_ENABLED"_s}}}}};
    if (!gfn.isEmpty()) variants[u"gfn"_s] = gfn;
    if (!variants.isEmpty()) out[u"variants"_s] = variants;
    return out;
}

} // namespace kumori
