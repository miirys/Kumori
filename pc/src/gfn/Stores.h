#pragma once

#include "core/Json.h"
#include "gfn/Models.h"

#include <QCoroTask>

#include <optional>

// The game stores an account can be connected to, as NVIDIA's account linking has them.
namespace kumori::stores {

struct Link {
    enum class State { Apart, Connected, Expired };
    enum class Sync { Unknown, Done, Private, NoProfile, Failed };
    QString code;    // "STEAM"
    QString name;
    bool links = false;  // it can be signed in to
    bool syncs = false;  // and its games come over by themselves
    int order = 0;
    State state = State::Apart;
    QString account; // the name there, where the store tells it
    Sync sync = Sync::Unknown;
    QDateTime synced;
    std::optional<int> games; // that GeForce NOW has
    bool operator==(const Link&) const = default;
};

// From the stores NVIDIA lists and what it has about the account. Those that can neither be
// connected nor synced are left out, unless they are connected already. Steam syncs, but is only
// connected in NVIDIA's own app.
QList<Link> links(const J& data);

QCoro::Task<QList<Link>> read(QString token);
// Where to sign in to the store. Its page goes on to `back`, on this computer, when it is done.
QCoro::Task<QUrl> signInPage(QString token, QString store, QString back);
QCoro::Task<void> sync(QString token, QString store);
QCoro::Task<void> disconnect(QString token, QString store);

// What came back to this computer from the browser.
struct Return {
    bool meant = false; // for the store that was asked about, and not some other request
    bool failed = false;
};
Return returned(const QByteArray& request, const QString& store);
// NVIDIA's own page, which says how it went.
QUrl closingPage(const QString& store, bool failed);

} // namespace kumori::stores
