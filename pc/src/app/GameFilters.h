#pragma once

#include "gfn/GameFilter.h"

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace kumori {

// The filters over a page of games, and what there is to choose from.
class GameFilters : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the app")
    Q_PROPERTY(bool any READ any NOTIFY changed)
    Q_PROPERTY(bool free READ free NOTIFY changed)
    Q_PROPERTY(bool owned READ owned NOTIFY changed)
    Q_PROPERTY(bool unplayed READ unplayed NOTIFY changed)
    Q_PROPERTY(bool favorite READ favorite NOTIFY changed)
    Q_PROPERTY(bool rays READ rays NOTIFY changed)
    Q_PROPERTY(QStringList stores READ stores NOTIFY changed)
    Q_PROPERTY(QStringList genres READ genres NOTIFY changed)
    // Lists of value and text, and which of the others there is anything for.
    Q_PROPERTY(QVariantList storeChoices READ storeChoices NOTIFY choicesChanged)
    Q_PROPERTY(QVariantList genreChoices READ genreChoices NOTIFY choicesChanged)
    Q_PROPERTY(bool anyFree READ anyFree NOTIFY choicesChanged)
    Q_PROPERTY(bool anyFavorite READ anyFavorite NOTIFY choicesChanged)
    Q_PROPERTY(bool anyUnplayed READ anyUnplayed NOTIFY choicesChanged)

public:
    using QObject::QObject;

    const GameFilter& now() const { return m_now; }
    bool any() const { return m_now.any(); }
    bool free() const { return m_now.free; }
    bool owned() const { return m_now.owned; }
    bool unplayed() const { return m_now.unplayed; }
    bool favorite() const { return m_now.favorite; }
    bool rays() const { return m_now.rays; }
    QStringList stores() const { return m_now.stores; }
    QStringList genres() const { return m_now.genres; }
    QVariantList storeChoices() const { return m_storeChoices; }
    QVariantList genreChoices() const { return m_genreChoices; }
    bool anyFree() const { return m_anyFree; }
    bool anyFavorite() const { return m_anyFavorite; }
    bool anyUnplayed() const { return m_anyUnplayed; }

    // "free", "owned", "unplayed", "favorite" or "rays".
    Q_INVOKABLE void toggle(const QString& what);
    Q_INVOKABLE void toggleStore(const QString& store);
    Q_INVOKABLE void toggleGenre(const QString& genre);
    Q_INVOKABLE void clear() { set({}); }
    void set(const GameFilter& f);

    void offer(const QList<Game>& games); // only what these have
    void offerAll();

signals:
    void changed();
    void choicesChanged();

private:
    void offer(const QStringList& stores, const QStringList& genres);

    GameFilter m_now;
    QVariantList m_storeChoices, m_genreChoices;
    bool m_anyFree = true, m_anyFavorite = false, m_anyUnplayed = false;
};

} // namespace kumori
