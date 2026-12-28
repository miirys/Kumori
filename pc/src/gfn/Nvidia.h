#pragma once

#include "core/Http.h"
#include "gfn/Models.h"

#include <QDateTime>

namespace kumori {

// A sign-in. `access` and `id` last about a day. `client` is the long lived token that renews
// them. `refresh` is the standard renewal token, which device sign-ins do not always get.
struct Tokens {
    QString access, refresh, id, client;
    QDateTime expiresAt;
    QString user; // needed to renew with the client token

    bool valid() const { return !access.isEmpty(); }
    bool canRenew() const { return !client.isEmpty() || !refresh.isEmpty(); }
    // The token GeForce NOW's services take: the ID token while it is valid, else the access token.
    QString service() const;
    QDateTime staleAt() const;

    QByteArray save() const;
    static Tokens load(const QByteArray& bytes);
};

struct Profile {
    QString userId, name, email;
    bool nameFromEmail = false;
    bool valid() const { return !userId.isEmpty(); }
    static Profile from(const QString& jwt);
};

struct DeviceChallenge {
    QString deviceCode, userCode, uri, uriComplete;
    int interval = 5;
    QDateTime expiresAt;
};

namespace nvidia {

struct Provider {
    QString idpId, streamingUrl;
};
struct ServerInfo {
    QString vpcId;
    QList<Region> regions;
};
struct Poll {
    enum State { Pending, SlowDown, Expired, Denied, Done } state = Pending;
    Tokens tokens;
};

QString defaultStreaming();
QString tierName(const QString& raw);
QDateTime jwtExpiry(const QString& token);

QCoro::Task<Provider> defaultProvider();
QCoro::Task<DeviceChallenge> startSignIn(Provider provider, QString deviceId);
QCoro::Task<Poll> pollSignIn(DeviceChallenge challenge);
QCoro::Task<Tokens> withClientToken(Tokens tokens);
QCoro::Task<Tokens> renew(Tokens tokens, QString userId);

// Asks the catalogue, and gives back its `data`.
QCoro::Task<J> ask(QString token, QString query, QJsonObject variables);
QCoro::Task<ServerInfo> serverInfo(QString streamingBase, QString token);
QCoro::Task<Membership> membership(QString token, QString userId, QString vpcId);
QCoro::Task<QList<Game>> library(QString token, QString vpcId);
QCoro::Task<QList<Game>> search(QString token, QString vpcId, QString text);
// One page of the whole catalogue, by text, filters or both. A cursor carries on where the last ended.
struct Found {
    QList<Game> games;
    int total = 0;
    QString next; // empty at the end
};
QCoro::Task<Found> find(QString token, QString vpcId, QString text, QJsonObject filters, QString cursor = {});
QCoro::Task<void> setFavorite(QString token, QString appId, bool on);
QCoro::Task<QList<Shelf>> shelves(QString token, QString vpcId);
QCoro::Task<QList<ActiveSession>> activeSessions(QString streamingBase, QString token, QString deviceId);

// The headers the account services expect, for requests made elsewhere (the play history).
void accountHeaders(HttpRequest& r);

} // namespace nvidia
} // namespace kumori
