#pragma once

#include "app/GameFilters.h"
#include "app/GameStores.h"
#include "app/RegionPing.h"
#include "core/Settings.h"
#include "gfn/Models.h"
#include "gfn/Nvidia.h"
#include "gfn/Plan.h"
#include "gfn/Playtime.h"

#include <QAbstractListModel>
#include <QFuture>
#include <QPromise>
#include <QSet>
#include <QTimer>

#include <memory>

namespace kumori {

// Games for a shelf or a grid. A change hands over a new list only when it is different, so the
// tiles on screen are left alone when nothing changed.
class GameList : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the app")
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role { GameRole = Qt::UserRole + 1 };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_games.size()); }
    QVariant data(const QModelIndex& i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{GameRole, "game"}}; }
    int count() const { return int(m_games.size()); }
    const QList<Game>& games() const { return m_games; }
    void set(const QList<Game>& games);
    void add(const QList<Game>& games); // at the end, those that are not there yet
    Q_INVOKABLE kumori::Game at(int i) const { return m_games.value(i); }

signals:
    void countChanged();

private:
    QList<Game> m_games;
};

// So many places, of which only the last ones come and go. Given a bare number, a Repeater makes all of
// its items anew each time that changes.
class Places : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int count READ count WRITE setCount NOTIFY countChanged)

public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_count; }
    QVariant data(const QModelIndex&, int) const override { return {}; }
    QHash<int, QByteArray> roleNames() const override { return {}; }
    int count() const { return m_count; }
    void setCount(int count);

signals:
    void countChanged();

private:
    int m_count = 0;
};

// The shelves of Home: "Also running", "Recently played", then the store's own rails.
class ShelfList : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the app")

public:
    enum Role { TitleRole = Qt::UserRole + 1, GamesRole };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex& i, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return {{TitleRole, "title"}, {GamesRole, "games"}}; }
    void set(const QList<Shelf>& shelves);

private:
    struct Row {
        QString title;
        GameList* games;
    };
    QList<Row> m_rows;
};

// The account and its games: sign-in, membership, library and running sessions.
class AppModel : public QObject {
    Q_OBJECT
    friend class StartTest; // signs in without an account
    QML_ELEMENT
    QML_UNCREATABLE("One per app")

    Q_PROPERTY(bool signedIn READ signedIn NOTIFY signedInChanged)
    Q_PROPERTY(bool starting READ starting NOTIFY startingChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY accountChanged)
    Q_PROPERTY(QString email READ email NOTIFY accountChanged)
    Q_PROPERTY(QString tier READ tier NOTIFY accountChanged)
    // "known", "none" for an account without a membership, "failed" when it couldn't be read, and "unknown" before that.
    Q_PROPERTY(QString plan READ planState NOTIFY accountChanged)
    Q_PROPERTY(QString planLine READ planLine NOTIFY accountChanged)
    Q_PROPERTY(QString timeLeft READ timeLeft NOTIFY accountChanged)
    Q_PROPERTY(bool unlimited READ unlimited NOTIFY accountChanged)
    Q_PROPERTY(double hoursShare READ hoursShare NOTIFY accountChanged)
    Q_PROPERTY(QString hoursText READ hoursText NOTIFY accountChanged)
    Q_PROPERTY(QString hoursLeft READ hoursLeft NOTIFY accountChanged)
    Q_PROPERTY(QString hoursWhole READ hoursWhole NOTIFY accountChanged)

    Q_PROPERTY(QString signInCode READ signInCode NOTIFY challengeChanged)
    Q_PROPERTY(QString signInAddress READ signInAddress NOTIFY challengeChanged)
    Q_PROPERTY(QUrl signInLink READ signInLink NOTIFY challengeChanged)
    Q_PROPERTY(QString signInNote READ signInNote NOTIFY challengeChanged)

    Q_PROPERTY(kumori::Game hero READ hero NOTIFY heroChanged)
    Q_PROPERTY(bool heroRunning READ heroRunning NOTIFY heroChanged)
    Q_PROPERTY(kumori::ShelfList* home READ home CONSTANT)
    Q_PROPERTY(kumori::GameList* library READ library CONSTANT)
    // Of the library, what its filters let through, sorted as it was asked for.
    Q_PROPERTY(kumori::GameList* shown READ shown CONSTANT)
    Q_PROPERTY(kumori::GameFilters* libraryFilters READ libraryFilters CONSTANT)
    Q_PROPERTY(kumori::GameFilters* searchFilters READ searchFilters CONSTANT)
    Q_PROPERTY(kumori::GameList* recent READ recent CONSTANT)
    Q_PROPERTY(kumori::GameList* banners READ banners CONSTANT)
    Q_PROPERTY(bool empty READ empty NOTIFY heroChanged)
    Q_PROPERTY(kumori::GameList* results READ results CONSTANT)
    Q_PROPERTY(QString searchState READ searchState NOTIFY searchChanged)
    Q_PROPERTY(int found READ found NOTIFY searchChanged) // in all, of which `results` holds those read so far

    Q_PROPERTY(kumori::GameStores* stores READ stores CONSTANT)
    Q_PROPERTY(QVariantList regions READ regions NOTIFY regionsChanged)
    Q_PROPERTY(QStringList running READ running NOTIFY sessionsChanged)
    Q_PROPERTY(QVariantList playedGames READ playedGames NOTIFY historyChanged)
    Q_PROPERTY(QVariantList playedWeeks READ playedWeeks NOTIFY historyChanged)
    Q_PROPERTY(bool historyChecked READ historyChecked NOTIFY historyChanged)
    Q_PROPERTY(int favoriteRevision READ favoriteRevision NOTIFY favoritesChanged) // goes up when a game is marked or not
    // The account's own list of sessions: "none" where there can be none, "missing"
    // without the helper that reads it, "sign-in", "reading", "ok",
    // "error", or "expired" when it was read before and needs that sign-in again.
    Q_PROPERTY(QString accountHistory MEMBER m_accountHistory NOTIFY accountHistoryChanged)

public:
    AppModel(Settings* settings, QObject* parent = nullptr);

    bool signedIn() const { return m_signedIn; }
    bool starting() const { return m_starting; }
    bool loading() const { return m_loading; }
    bool loaded() const { return m_loaded; }
    QString problem() const { return m_problem; }
    QString userName() const { return m_profile.name; }
    QString email() const { return m_profile.email; }
    QString tier() const { return m_membership ? m_membership->tier : QString(); }
    QString planState() const;
    QString planLine() const; // the plan by its name, or what is known in place of it
    QString timeLeft() const;
    // How much of the month's hours is left, from 0 to 1, or -1 when that is not known or has no end.
    double hoursShare() const;
    QString hoursLeft() const;  // "86 h left"
    QString hoursWhole() const; // "of 115 h", or nothing
    QString hoursText() const { return hoursWhole().isEmpty() ? hoursLeft() : hoursLeft() + u' ' + hoursWhole(); }
    bool unlimited() const { return m_membership && m_membership->unlimited; }
    const std::optional<Membership>& membership() const { return m_membership; }
    plan::State plan() const { return m_plan; }
    void setPlaying(bool on) { m_playing = on; }
    // Seconds of play left, counted down from `live` while a stream plays. Nothing when unknown.
    std::optional<double> secondsLeft(const QDateTime& live = {}) const;

    QString signInCode() const { return m_challenge.userCode; }
    QString signInAddress() const;
    QUrl signInLink() const { return QUrl(m_challenge.uriComplete); }
    QString signInNote() const { return m_note; }

    Game hero() const { return m_hero; }
    bool heroRunning() const { return !m_sessions.isEmpty(); }
    ShelfList* home() { return &m_home; }
    GameList* library() { return &m_sorted; }
    GameList* shown() { return &m_shown; }
    GameFilters* libraryFilters() { return &m_libraryFilters; }
    GameFilters* searchFilters() { return &m_searchFilters; }
    int found() const { return m_found; }
    GameList* recent() { return &m_recentList; }
    // What Home's banner turns through: the game it opens on, then the last ones played.
    GameList* banners() { return &m_banners; }
    GameList* results() { return &m_results; }
    bool empty() const { return m_library.isEmpty() && m_shelves.isEmpty() && m_sessions.isEmpty(); }
    QString searchState() const { return m_searchState; }
    GameStores* stores() const { return m_stores; }
    QVariantList regions() const;
    QStringList running() const;
    QVariantList playedGames() const;
    QVariantList playedWeeks() const;
    bool historyChecked() const { return m_historyChecked; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void beginSignIn();
    Q_INVOKABLE void openSignInPage();
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void load();
    // Where NVIDIA lists its memberships, the free one as well.
    Q_INVOKABLE void openMemberships();
    Q_INVOKABLE void readMembership() { refreshMembership(); }
    Q_INVOKABLE void search(const QString& text);
    Q_INVOKABLE bool isFavorite(const kumori::Game& g) const { return m_favorites.value(g.id, g.favorite); }
    Q_INVOKABLE void setFavorite(const kumori::Game& g, bool on);
    int favoriteRevision() const { return m_favoriteRevision; }
    Q_INVOKABLE void moreResults(); // the next ones, if there are any
    // The window is back in front after a while: the running games and the time left have moved on.
    Q_INVOKABLE void cameBack();
    Q_INVOKABLE kumori::Game bannerToEnd() const;
    Q_INVOKABLE bool isRunning(const kumori::Game& g) const { return sessionFor(g).has_value(); }
    // "Played yesterday" and "142 hours on Steam", for the game page.
    Q_INVOKABLE QString playedLine(const kumori::Game& g) const;
    Q_INVOKABLE QString hoursLine(const kumori::Game& g) const;
    Q_INVOKABLE kumori::Game gameTitled(const QString& title) const;
    // Playtime's summary: what was played in the last month, and its share of the month's time.
    Q_INVOKABLE QVariantMap playSummary() const;
    Q_INVOKABLE void readAccountHistory();
    // The same, with NVIDIA's sign-in shown on the display named here.
    Q_INVOKABLE void signInToAccount(const QString& display);
    Q_INVOKABLE QString accountDisplay() const; // a new name for the screen its page is shown on
    Q_INVOKABLE void endAccountSignIn();
    Q_INVOKABLE QString bestStream() const;

    // ---- For the player ----
    QCoro::Task<QString> serviceToken(bool force = false);
    QCoro::Task<void> refreshSessions();
    // What the server says of a session just now: its status, 0 when it is not listed, and nothing
    // when the server cannot be reached.
    QCoro::Task<std::optional<int>> askAbout(QString sessionId);
    QCoro::Task<void> refreshMembership();
    // An answer without games is only believed after something was changed that could be the reason.
    QCoro::Task<void> refreshLibrary(bool mayBeEmpty = false);
    const QList<ActiveSession>& sessions() const { return m_sessions; }
    std::optional<ActiveSession> sessionFor(const Game& g) const;
    std::optional<ActiveSession> listed(const QString& id) const;
    std::optional<Game> gameFor(const QString& appId) const;
    bool isEnding() const { return !m_ending.isEmpty(); }
    void hideWhileEnding(const QString& id);
    void doneEnding(const QString& id);
    QCoro::Task<void> windingDown(QString id);
    QString streamingBase() const { return m_base; }
    // Where to ask for a rig: the chosen location, or wherever the account is served from.
    QString place() const;
    // The same, and then the service's own choice for when the nearest region cannot help.
    QStringList places() const;
    void addPlayed(const Game& g, int seconds);
    QString deviceId() const { return m_deviceId; }

    // Fills the model with made-up games, for screenshots and tests. Nothing touches the network.
    void useFixtures(const QString& state);

signals:
    void favoritesChanged();
    void signedInChanged();
    void startingChanged();
    void loadingChanged();
    void loadedChanged();
    void problemChanged();
    void accountChanged();
    void challengeChanged();
    void heroChanged();
    void searchChanged();
    void regionsChanged();
    void sessionsChanged();
    void historyChanged();
    void accountHistoryChanged();

private:
    QCoro::Task<void> startUp();
    QCoro::Task<void> signIn(int run);
    QCoro::Task<Tokens> renewal(Tokens t, int epoch);
    QCoro::Task<void> freshClientToken(std::shared_ptr<QPromise<void>> done);
    QCoro::Task<void> reload(int epoch);
    QCoro::Task<void> readPlan(QString token, int epoch);
    void setPlan(plan::State state, const std::optional<Membership>& m, bool failed = false);
    // `asked` is what loadAll begins with, where that is on its way already.
    QCoro::Task<void> loadAll(QString token, int epoch, std::optional<QCoro::Task<nvidia::ServerInfo>> asked = {});
    void searchAgain(std::chrono::milliseconds pause);
    QCoro::Task<void> searchNow(QString text, int run, std::chrono::milliseconds pause);
    QCoro::Task<void> moreNow(int run);
    QCoro::Task<void> keepFavorite(Game g, bool on);
    void markFavorite(const Game& g, bool on);
    void sift(); // the library through its filters
    QCoro::Task<void> comeBack();

    void sameSignIn(int epoch) const;
    void endSignIn(const QString& note, bool byPerson);
    void store(Tokens t);
    void claimHistory(const QString& userId);
    void enter(); // into the account the tokens are for
    void setProblem(const QString& p);
    void setLibrary(QList<Game> games);
    void showSessions();
    void arrange(); // the hero and Home's shelves, from the library, the rails and the sessions
    Game featured() const;

    Settings* m_settings;
    GameStores* m_stores;
    QString m_deviceId;
    bool m_signedIn = false, m_starting = true, m_loaded = false, m_loading = false, m_fixtures = false;
    QString m_problem;
    Profile m_profile;
    std::optional<Membership> m_membership;
    plan::State m_plan = plan::State::Unknown;
    bool m_planFailed = false;
    int m_planTries = 0;
    QTimer m_planAgain;
    QDateTime m_membershipAt, m_libraryAt, m_clientCheckedAt, m_renewedAt;

    DeviceChallenge m_challenge;
    QString m_note;
    bool m_noteExplains = false;
    int m_signInRun = 0;

    Tokens m_tokens;
    std::optional<QFuture<Tokens>> m_renewing;
    QFuture<void> m_freshening;
    // Goes up at every sign-out. Work that began before then lets go of its answer.
    int m_epoch = 0;

    QString m_base, m_vpc;
    QList<Region> m_regions;
    RegionPing m_distances;
    QDateTime m_measuredAt;
    QList<Game> m_library;
    QList<Shelf> m_shelves;
    QList<ActiveSession> m_sessions, m_listed;
    QSet<QString> m_ending, m_ended;
    Game m_hero;
    ShelfList m_home;
    GameList m_recentList{this};
    GameList m_banners{this};
    GameList m_sorted, m_shown, m_results;
    GameFilters m_libraryFilters, m_searchFilters;
    QString m_searchText, m_searchNext;
    int m_found = 0;
    bool m_readingMore = false;
    QHash<QString, bool> m_favorites; // changed here, which the catalogue can be slow to follow
    int m_favoriteRevision = 0;
    QString m_sort;

    QString m_searchState = QStringLiteral("idle");
    int m_searchRun = 0;
    PlayHistory m_history;
    bool m_historyChecked = false;
    void findHelper();
    QCoro::Task<void> findPlayed();
    void askHelper(const QString& display);
    bool canReadAccount() const;
    void renewAccount();
    void heardFromHelper(const J& answer, bool quietly);
    int m_accountCall = 0;
    QString m_accountHistory = QStringLiteral("none"), m_accountBefore; // what it was before the sign-in was opened
    QDateTime m_accountHistoryAt;
    QTimer m_renews;
    bool m_playing = false;
    // Games that were played but are not in the library, by simplified title. One that GeForce NOW
    // no longer has stays invalid and is not asked for again.
    QHash<QString, Game> m_elsewhere;
};

} // namespace kumori
