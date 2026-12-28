#pragma once

#include "gfn/Models.h"

#include <QJsonObject>

namespace kumori {

// Which games to show. The same choice works on the games that are here and in the catalogue.
struct GameFilter {
    bool free = false;      // free to play
    bool owned = false;     // in the account's library
    bool unplayed = false;
    bool favorite = false;
    bool rays = false;      // plays with RTX on. Only the catalogue knows
    QStringList stores;     // any of these, by storeOf()
    QStringList genres;     // all of these, as the catalogue names them
    bool operator==(const GameFilter&) const = default;

    bool any() const { return *this != GameFilter(); }
    // One in the library counts for the stores it is owned on, and not for every store that has it.
    bool lets(const Game& g) const;
    QJsonObject fields() const; // for the catalogue

    // A store by the one code it goes by here, "OTHER" for a publisher's own launcher.
    static QString storeOf(const QString& code);
    static QString storeName(const QString& store);
    static QString genreName(const QString& genre);
    static const QStringList& allStores();
    static const QStringList& allGenres();
};

} // namespace kumori
