#include "app/GameFilters.h"

#include <algorithm>

namespace kumori {

using namespace Qt::StringLiterals;

void GameFilters::set(const GameFilter& f)
{
    if (f == m_now) return;
    m_now = f;
    emit changed();
}

void GameFilters::toggle(const QString& what)
{
    auto f = m_now;
    bool* one = what == u"free" ? &f.free : what == u"owned" ? &f.owned : what == u"unplayed" ? &f.unplayed : what == u"favorite" ? &f.favorite : what == u"rays" ? &f.rays : nullptr;
    if (!one) return;
    *one = !*one;
    set(f);
}

static void turn(QStringList& list, const QString& one)
{
    if (!list.removeOne(one)) list << one;
}

void GameFilters::toggleStore(const QString& store)
{
    auto f = m_now;
    turn(f.stores, store);
    set(f);
}

void GameFilters::toggleGenre(const QString& genre)
{
    auto f = m_now;
    turn(f.genres, genre);
    set(f);
}

void GameFilters::offer(const QStringList& stores, const QStringList& genres)
{
    const auto choices = [](const QStringList& all, QString (*name)(const QString&)) {
        QVariantList out;
        for (const auto& one : all) out << QVariantMap{{u"value"_s, one}, {u"text"_s, name(one)}};
        std::ranges::stable_sort(out, [](const QVariant& a, const QVariant& b) {
            const auto x = a.toMap(), y = b.toMap();
            const bool xLast = x[u"value"_s] == u"OTHER"_s, yLast = y[u"value"_s] == u"OTHER"_s;
            return xLast != yLast ? yLast : x[u"text"_s].toString().localeAwareCompare(y[u"text"_s].toString()) < 0;
        });
        return out;
    };
    m_storeChoices = choices(stores, &GameFilter::storeName);
    m_genreChoices = choices(genres, &GameFilter::genreName);
}

void GameFilters::offerAll()
{
    offer(GameFilter::allStores(), GameFilter::allGenres());
    emit choicesChanged();
}

void GameFilters::offer(const QList<Game>& games)
{
    QStringList stores, genres;
    m_anyFree = m_anyFavorite = m_anyUnplayed = false;
    for (const auto& g : games) {
        for (const auto& v : g.variants) {
            const QString s = GameFilter::storeOf(v.store);
            if (v.owned && !stores.contains(s)) stores << s;
        }
        for (const auto& k : g.kinds) {
            if (k == u"FREE_TO_PLAY") m_anyFree = true;
            else if (!genres.contains(k)) genres << k;
        }
        m_anyFavorite = m_anyFavorite || g.favorite;
        m_anyUnplayed = m_anyUnplayed || !g.lastPlayed().isValid();
    }
    offer(stores, genres);
    // What is gone from the library can't be taken off again by hand.
    auto f = m_now;
    f.stores.removeIf([&](const QString& s) { return !stores.contains(s); });
    f.genres.removeIf([&](const QString& g) { return !genres.contains(g); });
    f.free = f.free && m_anyFree;
    f.favorite = f.favorite && m_anyFavorite;
    f.unplayed = f.unplayed && m_anyUnplayed;
    emit choicesChanged();
    set(f);
}

} // namespace kumori
