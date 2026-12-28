#pragma once

#include "core/Json.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace kumori {

struct Variant {
    Q_GADGET
    QML_VALUE_TYPE(gameVariant)
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString store MEMBER store)
    Q_PROPERTY(bool owned MEMBER owned)
public:
    QString id;
    QString store;
    QString url; // its page in that store
    QDateTime lastPlayed;
    bool selected = false; // picked on the account
    bool owned = false;    // in the player's library on that store
    QString status;        // "AVAILABLE", "PATCHING" or "SERVER_MAINTENANCE", where the service says so
    bool operator==(const Variant&) const = default;
};

struct Game {
    Q_GADGET
    QML_VALUE_TYPE(game)
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString title MEMBER title)
    Q_PROPERTY(QString publisher MEMBER publisher)
    Q_PROPERTY(QStringList genres MEMBER genres)
    Q_PROPERTY(QString summary MEMBER summary)
    Q_PROPERTY(QString hero MEMBER hero)
    Q_PROPERTY(QString logo MEMBER logo)
    Q_PROPERTY(QString poster READ poster)
    Q_PROPERTY(QString card READ card)
    Q_PROPERTY(QString thumb READ thumb)
    Q_PROPERTY(QStringList screenshots MEMBER screenshots)
    Q_PROPERTY(QString line READ line)
    Q_PROPERTY(bool valid READ valid)
    Q_PROPERTY(int stores READ stores)
    Q_PROPERTY(bool favorite MEMBER favorite)
public:
    QString id;
    QString title;
    QString publisher;
    QStringList genres;
    QStringList kinds;     // the genres as the catalogue names them, "FREE_TO_PLAY" among them
    bool favorite = false; // marked on the account
    QString hero;   // wide art for backgrounds
    QString boxArt; // portrait
    QString banner; // landscape art for tiles
    QString logo;   // its name as it is drawn on the box, with nothing behind it
    QList<Variant> variants;
    QString summary;
    QStringList screenshots;

    bool operator==(const Game&) const = default;

    static std::optional<Game> from(const J& j);

    bool valid() const { return !id.isEmpty(); }
    int stores() const { return int(variants.size()); }
    // Portrait art; the wide picture at a card's size, a ninth of the pixels; and one small enough
    // for a row in a list.
    QString poster() const { return boxArt.isEmpty() ? banner : boxArt; }
    QString card() const { return sized(hero.isEmpty() ? banner : hero, 1280); }
    QString thumb() const { return sized(hero.isEmpty() ? banner : hero, 320); }
    QString line() const { return genres.mid(0, 2).join(QStringLiteral(", ")); }
    static QString genreLabel(const QString& raw);

    QDateTime lastPlayed() const;
    // The one picked on the account, else one the player owns, else the first.
    const Variant* launchVariant() const;
    const Variant* variant(const QString& id) const;
    bool matches(const QString& appId) const; // this game, or any store's version of it

    // The same picture at another width, where the image server resizes.
    static QString sized(const QString& url, int width);
};

struct Shelf {
    QString id;
    QString title;
    QList<Game> games;
    bool operator==(const Shelf&) const = default;
};

// A session running in the cloud for this account, possibly started on another device.
struct ActiveSession {
    QString sessionId;
    QString appId;
    int status = 2;
    QString streamingBase;
    QString serverHost; // the rig or region that owns it; claims go there first
    QStringList hosts = {}; // others that may know it, for when that one no longer does
    bool operator==(const ActiveSession&) const = default;

    static std::optional<ActiveSession> from(const J& j, const QString& base);
};

struct AllowedMode {
    int width = 0, height = 0, fps = 0;
    bool operator==(const AllowedMode&) const = default;
};

struct Membership {
    QString tier;
    QList<AllowedMode> modes;
    QStringList frameMultipliers; // for DLSS frame generation, as "3X". Empty when it isn't said
    std::optional<double> hoursLeft;
    std::optional<double> hoursTotal; // this month's, with what was bought and carried over
    bool unlimited = false;
    // What may be changed about a stream and a game's DLSS.
    bool hdr = false, scaling = false, rays = false, framing = false, finerHud = false, keepsSettings = false;
    bool operator==(const Membership&) const = default;
};

struct Region {
    QString name;
    QString url;
    bool operator==(const Region&) const = default;
};

namespace stores {
QString label(const QString& code, const QString& publisher = {});
// One short word, for tight places such as the game page's caption.
QString shortLabel(const QString& code, const QString& publisher = {});
}

QDateTime isoDate(const QString& s);

} // namespace kumori
