#pragma once

#include "app/StoreSignIn.h"
#include "gfn/Stores.h"

#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace kumori {

class AppModel;

// The stores the account is connected to, and connecting, syncing and disconnecting them. A store is
// signed in to in the player's own browser. No password and no token of a store comes by here.
class GameStores : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Part of the account")
    // "unread", "reading", "ready" or "failed". What was read last stays while it is read again.
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // code, name, connected, expired, account, about, doing ("", "opening", "browser", "syncing", "leaving"), problem, syncs and links.
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)

public:
    GameStores(AppModel* app);

    QString state() const { return m_state; }
    QVariantList list() const;

    Q_INVOKABLE void read();
    Q_INVOKABLE void connectTo(const QString& store);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void sync(const QString& store);
    Q_INVOKABLE void leave(const QString& store);

    void reset(); // for another account
    void showFixture(const QString& state, const QList<stores::Link>& links);

signals:
    void changed();

private:
    QCoro::Task<void> readNow();
    QCoro::Task<void> openSignIn(QString store, int run);
    QCoro::Task<void> syncNow(QString store, int run, bool justConnected);
    QCoro::Task<void> leaveNow(QString store, int run);
    const stores::Link* find(const QString& store) const;
    void doing(const QString& store, const QString& what, const QString& problem = {});
    QString about(const stores::Link& l) const;

    AppModel* m_app;
    QString m_state = QStringLiteral("unread");
    QList<stores::Link> m_links;
    QString m_store, m_doing;            // one at a time
    QHash<QString, QString> m_problems;
    QPointer<StoreSignIn> m_signIn;
    int m_run = 0, m_account = 0;
    bool m_fixture = false;
};

} // namespace kumori
