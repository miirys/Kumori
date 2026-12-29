#include "app/AppModel.h"

#include "core/Http.h"
#include "core/Secrets.h"

#include <QCollator>
#include <QCoroFuture>
#include <QCoroTimer>
#include <QCryptographicHash>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif
#include <QDesktopServices>
#include <QDir>
#include <QLocale>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QSslConfiguration>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <algorithm>
#include <chrono>

namespace kumori {

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

static Q_LOGGING_CATEGORY(playtimeLog, "kumori.playtime")
static Q_LOGGING_CATEGORY(accountLog, "kumori.account")

static QDateTime now() { return QDateTime::currentDateTimeUtc(); }

// A connection that is sure to be needed in a moment, opened while something else is waited for. The
// far end only sees it a little sooner: the request that comes next goes through it.
static void reach(const QString& address)
{
    auto how = QSslConfiguration::defaultConfiguration();
    how.setAllowedNextProtocols({QSslConfiguration::ALPNProtocolHTTP2, QSslConfiguration::NextProtocolHttp1_1});
    if (const QUrl url(address); url.scheme() == u"https") http::manager()->connectToHostEncrypted(url.host(), quint16(url.port(443)), how);
}

// ---- Lists ----

QVariant GameList::data(const QModelIndex& i, int role) const
{
    return role == GameRole && i.row() >= 0 && i.row() < m_games.size() ? QVariant::fromValue(m_games[i.row()]) : QVariant();
}

void GameList::set(const QList<Game>& games)
{
    if (games == m_games) return;
    const auto before = m_games.size();
    beginResetModel();
    m_games = games;
    endResetModel();
    if (before != m_games.size()) emit countChanged();
}

void GameList::add(const QList<Game>& games)
{
    QSet<QString> had;
    for (const auto& g : m_games) had << g.id;
    QList<Game> fresh;
    for (const auto& g : games) {
        if (had.contains(g.id)) continue;
        had << g.id;
        fresh << g;
    }
    if (fresh.isEmpty()) return;
    beginInsertRows({}, int(m_games.size()), int(m_games.size() + fresh.size()) - 1);
    m_games += fresh;
    endInsertRows();
    emit countChanged();
}

void Places::setCount(int count)
{
    count = std::max(0, count);
    if (count == m_count) return;
    if (count > m_count) {
        beginInsertRows({}, m_count, count - 1);
        m_count = count;
        endInsertRows();
    } else {
        beginRemoveRows({}, count, m_count - 1);
        m_count = count;
        endRemoveRows();
    }
    emit countChanged();
}

QVariant ShelfList::data(const QModelIndex& i, int role) const
{
    if (i.row() < 0 || i.row() >= m_rows.size()) return {};
    return role == TitleRole ? QVariant(m_rows[i.row()].title) : role == GamesRole ? QVariant::fromValue(m_rows[i.row()].games) : QVariant();
}

void ShelfList::set(const QList<Shelf>& shelves)
{
    // Shelves that stay keep their rows, so a refresh after a stream does not rebuild Home or
    // lose the place the player was at.
    for (int i = 0; i < shelves.size(); ++i) {
        int at = -1;
        for (int k = i; k < m_rows.size(); ++k) {
            if (m_rows[k].title == shelves[i].title) {
                at = k;
                break;
            }
        }
        if (at < 0) {
            beginInsertRows({}, i, i);
            m_rows.insert(i, {shelves[i].title, new GameList(this)});
            m_rows[i].games->set(shelves[i].games);
            endInsertRows();
            continue;
        }
        if (at != i) {
            beginMoveRows({}, at, at, {}, i);
            m_rows.move(at, i);
            endMoveRows();
        }
        m_rows[i].games->set(shelves[i].games);
    }
    if (m_rows.size() > shelves.size()) {
        beginRemoveRows({}, int(shelves.size()), int(m_rows.size()) - 1);
        while (m_rows.size() > shelves.size()) m_rows.takeLast().games->deleteLater();
        endRemoveRows();
    }
}

// ---- Start and sign-in ----

static QString servedFrom(const Settings* settings)
{
    // The sign-in goes along with every question there, so nothing but a place of NVIDIA's will do.
    const QUrl kept(settings->value("servedFrom").toString(), QUrl::StrictMode);
    return kept.scheme() == u"https" && kept.host().endsWith(u".nvidiagrid.net") ? kept.toString() : nvidia::defaultStreaming();
}

AppModel::AppModel(Settings* settings, QObject* parent)
    : QObject(parent), m_settings(settings), m_stores(new GameStores(this)), m_deviceId(settings->stableId("deviceId")), m_base(servedFrom(settings))
{
    connect(&m_distances, &RegionPing::changed, this, [this] { if (!m_distances.running()) emit regionsChanged(); });
    m_planAgain.setSingleShot(true);
    connect(&m_planAgain, &QTimer::timeout, this, &AppModel::readMembership);
    connect(&m_renews, &QTimer::timeout, this, &AppModel::renewAccount);
    m_searchFilters.offerAll();
    connect(&m_libraryFilters, &GameFilters::changed, this, &AppModel::sift);
    connect(&m_searchFilters, &GameFilters::changed, this, [this] { searchAgain(60ms); });
    connect(settings, &Settings::changed, this, [this] { if (m_sort != m_settings->librarySort()) sift(); });
}

QString AppModel::signInAddress() const { return QString(m_challenge.uri).remove(u"https://"_s); }

void AppModel::start()
{
    if (m_fixtures) return;
    findHelper();
    m_renews.start(10min);
    // Someone has been signed in here before, so the games and the membership are asked for next, once it
    // is known where the account is served from.
    if (!m_settings->value("historyOwner").toString().isEmpty())
        for (const QString& place : {u"https://games.geforce.com"_s, u"https://mes.geforcenow.com"_s}) reach(place);
    startUp();
}

QCoro::Task<void> AppModel::startUp()
{
    const Tokens t = Tokens::load(co_await secrets::load());
    if (t.valid()) {
        m_tokens = t;
        m_profile = Profile::from(t.id.isEmpty() ? t.access : t.id);
        if (!m_profile.valid()) m_profile = Profile::from(t.access);
        if (!m_profile.valid()) m_profile = {t.user, u"Player"_s, {}, false};
        enter();
        emit signedInChanged();
        emit accountChanged();
        co_await reload(m_epoch);
    }
    m_starting = false;
    emit startingChanged();
}

void AppModel::enter()
{
    m_signedIn = true;
    claimHistory(m_profile.userId);
    // The saved history can hold a year of sessions. It is read beside the first load.
    const int epoch = m_epoch;
    QtConcurrent::run(&PlayHistory::remembered).then(this, [this, epoch](PlayHistory h) {
        if (epoch != m_epoch) return;
        if (m_history.sessions.isEmpty()) m_history = std::move(h);
        m_historyChecked = true;
        emit historyChanged();
    });
}

// The history kept here belongs to one account. Another one signing in starts empty. The account
// is remembered as a hash, not by its id.
void AppModel::claimHistory(const QString& userId)
{
    const QString owner = QString::fromLatin1(QCryptographicHash::hash(userId.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
    const QString last = m_settings->value("historyOwner").toString();
    if (last == owner) return;
    if (!last.isEmpty()) {
        PlayHistory::forget();
        m_settings->keep("accountHistory", false);
        m_settings->keep("accountReadAt", {});
        if (m_accountHistory != u"none" && m_accountHistory != u"missing") m_accountHistory = u"sign-in"_s;
        emit accountHistoryChanged();
        m_history = {};
        m_settings->keep("streamed", {});
        emit historyChanged();
    }
    m_settings->keep("historyOwner", owner);
}

void AppModel::beginSignIn()
{
    if (!m_fixtures) signIn(++m_signInRun);
}

void AppModel::openSignInPage()
{
    if (!m_challenge.uriComplete.isEmpty()) QDesktopServices::openUrl(signInLink());
}

QCoro::Task<void> AppModel::signIn(int run)
{
    const auto over = [this, run] { return run != m_signInRun || m_signedIn; };
    // A note about the sign-in itself (it ended, a code was declined) stays up with the next code.
    // One about the network does not.
    bool keepNote = m_noteExplains;
    int failures = 0;
    while (!over()) {
        QString trouble;
        try {
            const auto provider = co_await nvidia::defaultProvider();
            const auto c = co_await nvidia::startSignIn(provider, m_deviceId);
            if (over()) co_return;
            m_base = provider.streamingUrl;
            m_challenge = c;
            failures = 0;
            if (!keepNote) {
                m_note.clear();
                m_noteExplains = false;
            }
            keepNote = false;
            emit challengeChanged();
            int wait = c.interval, blips = 0;
            while (now() < c.expiresAt) {
                co_await QCoro::sleepFor(std::chrono::seconds(wait));
                if (over()) co_return;
                nvidia::Poll answer;
                try {
                    answer = co_await nvidia::pollSignIn(c);
                    blips = 0;
                } catch (const ApiError&) {
                    // One dropped request must not replace the code: it may be being typed.
                    if (++blips > 12) throw;
                    continue;
                }
                if (over()) co_return;
                if (answer.state == nvidia::Poll::SlowDown) wait += 5;
                if (answer.state == nvidia::Poll::Expired) break;
                if (answer.state == nvidia::Poll::Denied) {
                    m_note = u"The sign-in was declined, so here\u2019s a new code"_s;
                    keepNote = m_noteExplains = true;
                    break;
                }
                if (answer.state != nvidia::Poll::Done) continue;
                Tokens t = answer.tokens;
                try {
                    t = co_await nvidia::withClientToken(t);
                } catch (const ApiError&) {
                }
                if (over()) co_return;
                store(t);
                m_starting = true;
                enter();
                m_challenge = {};
                m_note.clear();
                m_noteExplains = false;
                emit startingChanged();
                emit signedInChanged();
                emit challengeChanged();
                co_await reload(m_epoch);
                m_starting = false;
                emit startingChanged();
                co_return;
            }
        } catch (const ApiError& e) {
            trouble = e.code() > 0 ? u"NVIDIA answered with error %1. Trying again."_s.arg(e.code()) : e.message();
        }
        if (over()) co_return;
        if (!trouble.isEmpty()) {
            m_note = trouble;
            keepNote = m_noteExplains = false;
            // A code that ran out can't be used, so it doesn't stay up.
            if (m_challenge.expiresAt.isValid() && m_challenge.expiresAt <= now()) m_challenge = {};
            emit challengeChanged();
            ++failures;
            co_await QCoro::sleepFor(std::chrono::seconds(std::min(30, 2 << std::min(failures, 4))));
        }
    }
}

void AppModel::signOut() { endSignIn({}, true); }

void AppModel::endSignIn(const QString& note, bool)
{
    ++m_epoch;
    ++m_signInRun;
    ++m_searchRun;
    m_renewing.reset();
    m_clientCheckedAt = m_renewedAt = {};
    m_note = note;
    m_noteExplains = !note.isEmpty();
    m_vpc.clear();
    m_stores->reset();
    m_tokens = {};
    secrets::save({});
    m_signedIn = m_loaded = m_loading = m_historyChecked = false;
    m_profile = {};
    m_membership.reset();
    m_plan = plan::State::Unknown;
    m_planFailed = false;
    m_planTries = 0;
    m_planAgain.stop();
    m_library.clear();
    m_shelves.clear();
    m_sessions.clear();
    m_elsewhere.clear();
    m_listed.clear();
    m_ending.clear();
    m_ended.clear();
    m_regions.clear();
    m_challenge = {};
    m_sorted.set({});
    m_libraryFilters.clear();
    m_libraryFilters.offer({});
    m_favorites.clear();
    m_searchText.clear();
    m_searchNext.clear();
    m_searchFilters.clear();
    m_shown.set({});
    m_results.set({});
    m_searchState = u"idle"_s;
    setProblem({});
    arrange();
    emit signedInChanged();
    emit loadedChanged();
    emit accountChanged();
    emit challengeChanged();
    emit searchChanged();
    emit regionsChanged();
    emit sessionsChanged();
}

void AppModel::store(Tokens t)
{
    Profile p = t.id.isEmpty() ? Profile() : Profile::from(t.id);
    if (!p.valid() && !m_profile.valid()) p = Profile::from(t.access);
    if (p.valid()) {
        m_profile = p;
        emit accountChanged();
    }
    if (m_profile.valid()) t.user = m_profile.userId;
    m_tokens = t;
    secrets::save(t.save());
}

void AppModel::sameSignIn(int epoch) const
{
    if (epoch != m_epoch) throw ApiError(u"Sign in first."_s, 401);
}

QCoro::Task<Tokens> AppModel::renewal(Tokens t, int epoch)
{
    const QString user = m_profile.valid() ? m_profile.userId : t.user;
    Tokens fresh = co_await nvidia::renew(t, user);
    sameSignIn(epoch);
    store(fresh);
    m_renewedAt = m_clientCheckedAt = now();
    try {
        fresh = co_await nvidia::withClientToken(fresh);
        sameSignIn(epoch);
        store(fresh);
    } catch (const NetworkError&) {
    } catch (const ApiError& e) {
        if (epoch != m_epoch) throw;
    }
    co_return fresh;
}

QCoro::Task<void> AppModel::freshClientToken(std::shared_ptr<QPromise<void>> done)
{
    const int epoch = m_epoch;
    const Tokens had = m_tokens;
    try {
        const Tokens fresh = co_await nvidia::withClientToken(had);
        if (epoch == m_epoch && m_tokens.access == had.access) store(fresh);
    } catch (const ApiError&) {
    }
    done->finish();
}

// A token the services accept, renewed when it is about to run out or when one was just refused.
// Only a refused renewal ends the sign-in. A network failure or a busy server never does.
QCoro::Task<QString> AppModel::serviceToken(bool force)
{
    if (!m_tokens.valid()) throw ApiError(u"Sign in first."_s, 401);
    const int epoch = m_epoch;
    const QString expiredNote = u"Your sign-in has expired. Sign in again to continue."_s;
    // The client token keeps the sign-in alive, and it runs out too. A fresh one is fetched at
    // every start and a few times a day while the access token still works.
    const int recheck = m_tokens.client.isEmpty() ? 300 : 6 * 3600;
    if (m_tokens.staleAt() > now().addSecs(60) && (!m_clientCheckedAt.isValid() || m_clientCheckedAt.secsTo(now()) > recheck)) {
        m_clientCheckedAt = now();
        const auto done = std::make_shared<QPromise<void>>();
        m_freshening = done->future();
        done->start();
        freshClientToken(done);
    }
    // Only a renewal is asked for with it. Everything else goes on with the token there is.
    if (m_freshening.isRunning() && (force || m_tokens.staleAt() <= now().addSecs(300))) {
        const auto job = m_freshening;
        co_await job;
        sameSignIn(epoch);
    }
    const Tokens t = m_tokens;
    const bool expired = t.staleAt() <= now();
    if (!force && t.staleAt() > now().addSecs(300)) co_return t.service();
    // Several requests refused together each ask for a renewal. One answers them all.
    if (m_renewedAt.isValid() && m_renewedAt.secsTo(now()) < 30) co_return t.service();
    if (!t.canRenew()) {
        if (!expired && !force) co_return t.service();
        endSignIn(expiredNote, false);
        throw ApiError(u"Your sign-in has expired."_s, 401);
    }
    if (!m_renewing) {
        auto promise = std::make_shared<QPromise<Tokens>>();
        m_renewing = promise->future();
        promise->start();
        [](AppModel* self, std::shared_ptr<QPromise<Tokens>> p, Tokens t, int epoch) -> QCoro::Task<void> {
            std::exception_ptr failed;
            try {
                p->addResult(co_await self->renewal(t, epoch));
            } catch (...) {
                failed = std::current_exception();
            }
            if (epoch == self->m_epoch) self->m_renewing.reset();
            if (failed) p->setException(failed);
            p->finish();
        }(this, promise, t, epoch);
    }
    std::optional<ApiError> failure;
    bool refused = false;
    try {
        auto job = m_renewing ? *m_renewing : QFuture<Tokens>();
        const Tokens got = job.isValid() ? co_await job : m_tokens;
        sameSignIn(epoch);
        co_return got.service();
    } catch (const NetworkError& e) {
        failure = e;
    } catch (const ApiError& e) {
        failure = e;
        refused = e.code() >= 400 && e.code() <= 403;
    }
    if (epoch != m_epoch) throw ApiError(u"Sign in first."_s, 401);
    // While the token has not run out it is still worth using.
    if (!expired && !force) co_return m_tokens.service();
    if (refused) {
        endSignIn(expiredNote, false);
        throw ApiError(u"Your sign-in has expired."_s, 401);
    }
    throw *failure;
}

// ---- Loading ----

void AppModel::setProblem(const QString& p)
{
    if (p == m_problem) return;
    m_problem = p;
    emit problemChanged();
}

void AppModel::load()
{
    if (!m_fixtures) reload(m_epoch);
}

QCoro::Task<void> AppModel::reload(int epoch)
{
    if (epoch != m_epoch || m_loading) co_return;
    m_loading = true;
    emit loadingChanged();
    setProblem({});
    QString problem;
    try {
        auto provider = nvidia::defaultProvider();
        const QString token = co_await serviceToken();
        // Where the account is served from hardly ever changes. The place that was right the last time
        // is asked beside the question whether it still is, and its answer dropped if it isn't.
        std::optional<QCoro::Task<nvidia::ServerInfo>> info;
        if (m_settings->value("servedFrom").toString() == m_base) info = nvidia::serverInfo(m_base, token);
        try {
            const auto p = co_await provider;
            if (epoch == m_epoch) {
                if (m_base != p.streamingUrl) info.reset();
                m_base = p.streamingUrl;
                if (m_settings->value("servedFrom").toString() != m_base) m_settings->keep("servedFrom", m_base);
            }
        } catch (const ApiError&) {
        }
        bool refused = false;
        try {
            co_await loadAll(token, epoch, std::move(info));
        } catch (const ApiError& e) {
            if (e.code() != 401 && e.code() != 403) throw;
            refused = true;
        }
        // A service turned the token down before its time. Renew it and try once more.
        if (refused && epoch == m_epoch) co_await loadAll(co_await serviceToken(true), epoch);
        if (epoch == m_epoch && !m_loaded) {
            m_loaded = true;
            emit loadedChanged();
        }
    } catch (const ApiError& e) {
        problem = e.message();
    }
    if (epoch != m_epoch) co_return;
    m_loading = false;
    if (!problem.isEmpty()) setProblem(problem);
    emit loadingChanged();
}

QCoro::Task<void> AppModel::loadAll(QString token, int epoch, std::optional<QCoro::Task<nvidia::ServerInfo>> asked)
{
    const auto info = asked ? co_await *asked : co_await nvidia::serverInfo(m_base, token);
    if (epoch != m_epoch) co_return;
    m_vpc = info.vpcId;
    if (m_regions != info.regions) {
        m_regions = info.regions;
        m_measuredAt = {};
        emit regionsChanged();
    }
    if (!m_measuredAt.isValid() || m_measuredAt.secsTo(now()) > 1800) {
        m_measuredAt = now();
        m_distances.run(regions());
    }
    // Side by side. One after another, each would add its own wait to the first screen.
    auto games = nvidia::library(token, m_vpc);
    auto rails = nvidia::shelves(token, m_vpc);
    auto plan = readPlan(token, epoch);
    auto running = refreshSessions();
    const auto library = co_await games;
    std::optional<QList<Shelf>> shelves;
    try {
        shelves = co_await rails;
    } catch (const ApiError&) {
    }
    co_await running;
    if (epoch != m_epoch) co_return;
    if (shelves) m_shelves = *shelves;
    setLibrary(library);
    co_await plan;
}

// What the plan includes decides what a game may be asked for, so a failure is told from an account
// that has none, and is put right as soon as it can be.
QCoro::Task<void> AppModel::readPlan(QString token, int epoch)
{
    for (bool again = false;; again = true) {
        int code = 0;
        try {
            const auto m = co_await nvidia::membership(token, m_profile.userId, m_vpc);
            if (epoch == m_epoch) setPlan(plan::State::Known, m);
            co_return;
        } catch (const ApiError& e) {
            code = e.code();
        }
        if (epoch != m_epoch) co_return;
        qCInfo(accountLog) << "membership not read, status" << code;
        if (code == 404) {
            setPlan(plan::State::None, {});
            co_return;
        }
        if ((code == 401 || code == 403) && !again && m_planTries == 0) {
            try {
                token = co_await serviceToken(true);
                if (epoch != m_epoch) co_return;
                continue;
            } catch (const ApiError&) {
                if (epoch != m_epoch) co_return;
            }
        }
        // What was read before still holds.
        if (m_plan != plan::State::Known) setPlan(plan::State::Unknown, {}, true);
        m_planAgain.start(std::chrono::seconds(std::min(300, 5 << std::min(m_planTries++, 6))));
        co_return;
    }
}

void AppModel::setPlan(plan::State state, const std::optional<Membership>& m, bool failed)
{
    m_plan = state;
    m_membership = m;
    m_planFailed = failed;
    if (!failed) {
        m_membershipAt = now();
        m_planTries = 0;
        m_planAgain.stop();
    }
    emit accountChanged();
}

QString AppModel::planState() const { return m_plan == plan::State::Known ? u"known"_s : m_plan == plan::State::None ? u"none"_s : m_planFailed ? u"failed"_s : u"unknown"_s; }

QString AppModel::planLine() const
{
    if (m_plan == plan::State::None) return u"No membership"_s;
    if (m_planFailed) return u"Membership unavailable"_s;
    return tier();
}

void AppModel::openMemberships() { QDesktopServices::openUrl(QUrl(u"https://www.nvidia.com/en-us/geforce-now/memberships/"_s)); }

void AppModel::setLibrary(QList<Game> games)
{
    m_libraryAt = now();
    if (!m_favorites.isEmpty()) for (auto& g : games) g.favorite = isFavorite(g);
    if (m_library != games) {
        m_library = games;
        auto sorted = games;
        QCollator c;
        // A system with no language set has no order of its own, and would put 100 before 17.
        if (c.locale().language() == QLocale::C) c.setLocale(QLocale(QLocale::English, QLocale::UnitedStates));
        c.setNumericMode(true);
        c.setCaseSensitivity(Qt::CaseInsensitive);
        std::ranges::sort(sorted, [&](const Game& a, const Game& b) { return c.compare(a.title, b.title) < 0; });
        m_sorted.set(sorted);
        m_libraryFilters.offer(sorted);
        sift();
    }
    arrange();
}

void AppModel::setFavorite(const Game& g, bool on)
{
    if (!g.valid() || isFavorite(g) == on) return;
    markFavorite(g, on);
    if (!m_fixtures) keepFavorite(g, on);
}

QCoro::Task<void> AppModel::keepFavorite(Game g, bool on)
{
    const int epoch = m_epoch;
    try {
        co_await nvidia::setFavorite(co_await serviceToken(), g.id, on);
    } catch (const ApiError& e) {
        qCInfo(accountLog) << "a favourite wasn't kept" << e.code();
        if (epoch == m_epoch && isFavorite(g) == on) markFavorite(g, !on);
    }
}

void AppModel::markFavorite(const Game& g, bool on)
{
    m_favorites[g.id] = on;
    ++m_favoriteRevision;
    emit favoritesChanged();
    const auto at = m_libraryAt;
    setLibrary(m_library);
    m_libraryAt = at;
}

void AppModel::sift()
{
    m_sort = m_settings->librarySort();
    auto games = m_sorted.games();
    const auto& f = m_libraryFilters.now();
    if (f.any()) games.removeIf([&](const Game& g) { return !f.lets(g); });
    // Those never played come last, and stay in order.
    if (m_sort == u"played") std::ranges::stable_sort(games, [](const QDateTime& a, const QDateTime& b) { return b.isValid() ? a.isValid() && a > b : a.isValid(); }, &Game::lastPlayed);
    m_shown.set(games);
}

Game AppModel::featured() const
{
    // The player's own games: the one streamed the most here, then the last one played.
    const auto streamed = m_settings->value("streamed").toMap();
    const Game* top = nullptr;
    int most = 0;
    const Game* latest = nullptr;
    for (const auto& g : m_library) {
        const int s = streamed.value(g.id).toInt();
        if (s > most) {
            most = s;
            top = &g;
        }
        const auto played = g.lastPlayed();
        if (played.isValid() && (!latest || played > latest->lastPlayed())) latest = &g;
    }
    if (top) return *top;
    return latest ? *latest : Game();
}

void AppModel::arrange()
{
    // What runs may not be in the catalogue. The banner then goes on with the player's own games, and
    // there is bannerToEnd() for the session.
    const Game hero = (m_sessions.isEmpty() ? std::nullopt : gameFor(m_sessions.first().appId)).value_or(featured());
    QList<Shelf> rows;
    Shelf also{u"running"_s, u"Also running"_s, {}};
    for (const auto& s : m_sessions.mid(1)) if (const auto g = gameFor(s.appId)) also.games << *g;
    if (!also.games.isEmpty()) rows << also;
    Shelf recent{u"recent"_s, u"Recently played"_s, {}};
    for (const auto& g : m_library) if (g.lastPlayed().isValid()) recent.games << g;
    std::ranges::stable_sort(recent.games, [](const Game& a, const Game& b) { return a.lastPlayed() > b.lastPlayed(); });
    m_recentList.set(recent.games.mid(0, 12));
    // On Home the game in the banner is not shown twice.
    recent.games.removeIf([&](const Game& g) { return g.id == hero.id; });
    QList<Game> banners = recent.games.mid(0, 5);
    if (hero.valid()) banners.prepend(hero);
    // Nothing has been played yet: what NVIDIA puts first, and without that the library.
    const auto fill = [&](const QList<Game>& from) {
        for (const auto& g : from) if (banners.size() < 6 && !g.hero.isEmpty() && std::ranges::find(banners, g.id, &Game::id) == banners.end()) banners << g;
    };
    if (banners.isEmpty()) for (const auto& s : m_shelves) fill(s.games);
    if (banners.isEmpty()) fill(m_library);
    if (banners.isEmpty()) banners = m_library.mid(0, 1);
    m_banners.set(banners);
    m_hero = banners.value(0);
    recent.games = recent.games.mid(0, 12);
    if (!recent.games.isEmpty()) rows << recent;
    Shelf favorites{u"favorites"_s, u"Favorites"_s, {}};
    const auto mark = [&](const QList<Game>& from) {
        for (const auto& g : from) if (isFavorite(g) && std::ranges::find(favorites.games, g.id, &Game::id) == favorites.games.end()) favorites.games << g;
    };
    mark(m_sorted.games());
    for (const auto& s : m_shelves) mark(s.games);
    if (!favorites.games.isEmpty()) rows << favorites;
    for (auto s : m_shelves) {
        if (s.title.isEmpty()) s.title = u"More to play"_s;
        rows << s;
    }
    m_home.set(rows);
    emit heroChanged();
}

QCoro::Task<void> AppModel::refreshMembership()
{
    if (m_fixtures || !m_profile.valid()) co_return;
    const int epoch = m_epoch;
    try {
        const QString token = co_await serviceToken();
        if (epoch == m_epoch) co_await readPlan(token, epoch);
    } catch (const ApiError&) {
    }
}

QCoro::Task<void> AppModel::refreshLibrary(bool mayBeEmpty)
{
    if (m_fixtures || !m_loaded || m_vpc.isEmpty()) co_return;
    const int epoch = m_epoch;
    try {
        const auto games = co_await nvidia::library(co_await serviceToken(), m_vpc);
        if (epoch == m_epoch && (mayBeEmpty || !games.isEmpty())) setLibrary(games);
    } catch (const ApiError&) {
    }
}

void AppModel::cameBack()
{
    if (!m_fixtures && m_signedIn && !m_starting) comeBack();
}

QCoro::Task<void> AppModel::comeBack()
{
    if (!m_loaded) {
        co_await reload(m_epoch);
        co_return;
    }
    co_await refreshSessions();
    // One who has just joined on NVIDIA's website comes back to a plan.
    if (m_plan != plan::State::Known || !m_membershipAt.isValid() || m_membershipAt.secsTo(now()) > 600) co_await refreshMembership();
    if (m_stores->state() == u"ready") m_stores->read();
    if (m_libraryAt.secsTo(now()) > 1800) co_await refreshLibrary();
}

// ---- Running sessions ----

QCoro::Task<std::optional<int>> AppModel::askAbout(QString sessionId)
{
    try {
        const auto list = co_await nvidia::activeSessions(m_base, co_await serviceToken(), m_deviceId);
        for (const auto& s : list) if (s.sessionId == sessionId) co_return s.status;
        co_return 0;
    } catch (const std::exception&) {
        co_return std::nullopt;
    }
}

QCoro::Task<void> AppModel::refreshSessions()
{
    if (m_fixtures) co_return;
    const int epoch = m_epoch;
    try {
        const auto list = co_await nvidia::activeSessions(m_base, co_await serviceToken(), m_deviceId);
        if (epoch != m_epoch) co_return;
        m_listed = list;
        QSet<QString> ids;
        for (const auto& s : list) ids.insert(s.sessionId);
        m_ended.intersect(ids); // nothing to hide once the server stops listing it
        showSessions();
    } catch (const ApiError&) {
    }
}

void AppModel::showSessions()
{
    QList<ActiveSession> shown;
    for (const auto& s : m_listed) if (!m_ending.contains(s.sessionId) && !m_ended.contains(s.sessionId)) shown << s;
    if (shown == m_sessions) return;
    m_sessions = shown;
    arrange();
    emit sessionsChanged();
}

void AppModel::hideWhileEnding(const QString& id)
{
    m_ending.insert(id);
    showSessions();
}

void AppModel::doneEnding(const QString& id)
{
    m_ending.remove(id);
    showSessions();
}

// The server took the end and is still winding the session down. It stays off Home, and a new
// launch waits for it, until the list lets it go or a little while has passed.
QCoro::Task<void> AppModel::windingDown(QString id)
{
    m_ended.insert(id);
    const int epoch = m_epoch;
    for (const auto wait : {3s, 5s, 10s}) {
        co_await QCoro::sleepFor(wait);
        if (epoch != m_epoch) co_return;
        co_await refreshSessions();
        if (epoch != m_epoch) co_return;
        if (!m_ended.contains(id)) break;
    }
    m_ending.remove(id);
    showSessions();
}

// A session without a catalogue entry can still be ended. Only the confirmation gets this
// key, so the banner never offers to play it.
Game AppModel::bannerToEnd() const
{
    Game key;
    if (!m_sessions.isEmpty()) key.id = u"session|"_s + m_sessions.first().sessionId;
    return key;
}

std::optional<ActiveSession> AppModel::sessionFor(const Game& g) const
{
    if (g.id.startsWith(u"session|")) {
        const auto id = g.id.sliced(8);
        for (const auto& s : m_sessions) if (s.sessionId == id) return s;
        return std::nullopt;
    }
    for (const auto& s : m_sessions) if (g.matches(s.appId)) return s;
    return std::nullopt;
}

std::optional<ActiveSession> AppModel::listed(const QString& id) const
{
    for (const auto& s : m_listed) if (s.sessionId == id) return s;
    return std::nullopt;
}

std::optional<Game> AppModel::gameFor(const QString& appId) const
{
    if (appId.isEmpty()) return std::nullopt;
    for (const auto& g : m_library) if (g.matches(appId)) return g;
    for (const auto& s : m_shelves) for (const auto& g : s.games) if (g.matches(appId)) return g;
    return std::nullopt;
}

QStringList AppModel::running() const
{
    QStringList out;
    for (const auto& s : m_sessions) if (const auto g = gameFor(s.appId)) out << g->id;
    return out;
}

QString AppModel::place() const
{
    for (const auto& r : m_regions) if (r.name == m_settings->region()) return r.url;
    // Left to the service, a session can land far away. The nearest region is the one to ask.
    const QString nearest = m_distances.nearest();
    return nearest.isEmpty() ? m_base : nearest;
}

QStringList AppModel::places() const
{
    QStringList out{place()};
    if (std::ranges::none_of(m_regions, [this](const Region& r) { return r.name == m_settings->region(); }) && out.first() != m_base) out << m_base;
    return out;
}

QVariantList AppModel::regions() const
{
    QVariantList out;
    for (const auto& r : m_regions) out << QVariantMap{{u"name"_s, r.name}, {u"url"_s, r.url}, {u"ms"_s, m_distances.msOf(r.name)}};
    return out;
}

// ---- Search ----

void AppModel::search(const QString& text)
{
    m_searchText = text.trimmed();
    searchAgain(280ms);
}

void AppModel::searchAgain(std::chrono::milliseconds pause)
{
    const int run = ++m_searchRun;
    m_searchNext.clear();
    if (m_searchText.isEmpty() && !m_searchFilters.any()) {
        m_results.set({});
        m_found = 0;
        m_searchState = u"idle"_s;
        emit searchChanged();
        return;
    }
    if (m_fixtures) {
        QList<Game> hits;
        for (const auto& g : m_sorted.games()) if (g.title.contains(m_searchText, Qt::CaseInsensitive) && m_searchFilters.now().lets(g)) hits << g;
        m_results.set(hits);
        m_found = int(hits.size());
        m_searchState = hits.isEmpty() ? u"none"_s : u"found"_s;
        emit searchChanged();
        return;
    }
    searchNow(m_searchText, run, pause);
}

QCoro::Task<void> AppModel::searchNow(QString text, int run, std::chrono::milliseconds pause)
{
    // What was found last stays up while the next answer is on its way.
    if (m_results.count() == 0) {
        m_searchState = u"searching"_s;
        emit searchChanged();
    }
    co_await QCoro::sleepFor(pause);
    if (run != m_searchRun) co_return;
    QString state;
    try {
        const QString token = co_await serviceToken();
        if (m_vpc.isEmpty()) {
            const auto info = co_await nvidia::serverInfo(m_base, token);
            m_vpc = info.vpcId;
        }
        const auto found = co_await nvidia::find(token, m_vpc, text, m_searchFilters.now().fields());
        if (run != m_searchRun) co_return;
        m_results.set(found.games);
        m_searchNext = found.next;
        m_found = std::max(found.total, int(found.games.size()));
        state = found.games.isEmpty() ? u"none"_s : u"found"_s;
    } catch (const ApiError&) {
        state = u"failed"_s;
    }
    if (run != m_searchRun) co_return;
    if (state == u"failed") m_results.set({});
    m_searchState = state;
    emit searchChanged();
}

void AppModel::moreResults()
{
    if (!m_readingMore && !m_searchNext.isEmpty()) moreNow(m_searchRun);
}

QCoro::Task<void> AppModel::moreNow(int run)
{
    m_readingMore = true;
    try {
        const auto found = co_await nvidia::find(co_await serviceToken(), m_vpc, m_searchText, m_searchFilters.now().fields(), m_searchNext);
        if (run == m_searchRun) {
            m_results.add(found.games);
            m_searchNext = found.next;
            if (m_searchNext.isEmpty()) m_found = m_results.count();
            emit searchChanged();
        }
    } catch (const ApiError&) {
        // Asked for again when the page is scrolled on.
    }
    m_readingMore = false;
}

// ---- Time ----

std::optional<double> AppModel::secondsLeft(const QDateTime& live) const
{
    if (!m_membership) return std::nullopt;
    if (m_membership->unlimited) return std::numeric_limits<double>::infinity();
    if (!m_membership->hoursLeft) return std::nullopt;
    double used = 0;
    if (live.isValid()) used = std::max<double>(0, double(std::max(live, m_membershipAt).secsTo(now())));
    return std::max(0.0, *m_membership->hoursLeft * 3600 - used);
}

QString AppModel::timeLeft() const
{
    const auto s = secondsLeft();
    return s ? playtime::label(*s) : QString();
}

double AppModel::hoursShare() const
{
    const auto s = secondsLeft();
    if (!s || !std::isfinite(*s) || !m_membership->hoursTotal) return -1;
    return std::clamp(*s / 3600 / std::max(*m_membership->hoursTotal, 0.01), 0.0, 1.0);
}

QString AppModel::hoursLeft() const
{
    const auto s = secondsLeft();
    if (!s) return {};
    if (!std::isfinite(*s)) return u"Unlimited play time"_s;
    // Of 100 hours the minutes say nothing, of the last few they do.
    return (*s < 10 * 3600 ? playtime::label(*s) : u"%1 h"_s.arg(qint64(*s / 3600))) + u" left"_s;
}

QString AppModel::hoursWhole() const
{
    return hoursShare() < 0 ? QString() : u"of %1 h"_s.arg(qint64(std::llround(*m_membership->hoursTotal)));
}

void AppModel::addPlayed(const Game& g, int seconds)
{
    if (!g.valid() || seconds <= 0) return;
    auto m = m_settings->value("streamed").toMap();
    m[g.id] = m.value(g.id).toInt() + seconds;
    m_settings->keep("streamed", m);
    const auto from = QDateTime::currentDateTimeUtc().addSecs(-seconds);
    m_history = PlayHistory::remember({{g.title, from.toString(Qt::ISODateWithMs), seconds, from, true}});
    m_accountHistoryAt = {}; // the account's list has something new as well
    emit historyChanged();
    arrange();
}

// The helper on this computer that can read the account's own list, if it is there. It is a program
// of its own, because it takes a whole browser, and it only runs while it reads.
#ifdef Q_OS_LINUX
void AppModel::readAccountHistory()
{
    findPlayed();
    if (m_accountHistory == u"missing" && !m_fixtures) findHelper(); // it may have been put there since
    if (!m_signedIn || m_fixtures || !canReadAccount() || (m_accountHistoryAt.isValid() && m_accountHistoryAt.secsTo(now()) < 600)) return;
    askHelper({});
}

// Signed in there before. One that seemed to have ended, or could not be reached, may be good again.
bool AppModel::canReadAccount() const
{
    return m_settings->value("accountHistory").toBool() && (m_accountHistory == u"ok" || m_accountHistory == u"expired" || m_accountHistory == u"error" || m_accountHistory == u"broken");
}

// Every visit makes NVIDIA's sign-in last longer, so there is one a day even if Playtime is never opened.
// Not beside a game, and after one that failed not for hours.
void AppModel::renewAccount()
{
    if (!m_signedIn || m_fixtures || m_playing || !m_accountBefore.isEmpty() || !canReadAccount()) return;
    const auto good = m_settings->value("accountReadAt").toDateTime();
    if (good.isValid() && good.secsTo(now()) < 24 * 3600) return;
    if (m_accountHistoryAt.isValid() && m_accountHistoryAt.secsTo(now()) < 6 * 3600) return;
    askHelper({});
}

void AppModel::signInToAccount(const QString& display)
{
    if (!m_signedIn || display.isEmpty()) return;
    if (m_accountBefore.isEmpty()) m_accountBefore = m_accountHistory == u"reading" ? u"error"_s : m_accountHistory; // and not at a second try
    askHelper(display);
}

QString AppModel::accountDisplay() const
{
    // Next to the other things the sandbox shares with the computer. Outside of one nobody has made the folder.
    const QString folder = u"app/app.kumori.Kumori"_s;
    QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)).mkpath(folder);
    return folder + u"/account-%1"_s.arg(QDateTime::currentMSecsSinceEpoch());
}

void AppModel::endAccountSignIn()
{
    const QString before = std::exchange(m_accountBefore, {});
    if (m_accountHistory == u"ok" || before.isEmpty()) return;
    ++m_accountCall; // its answer comes too late
    // Closing it changes nothing: one that had expired still has, and one that could not be reached is not one that expired.
    m_accountHistory = before;
    emit accountHistoryChanged();
}

void AppModel::askHelper(const QString& display)
{
    // What there is stays in sight while it is read again.
    const bool quietly = display.isEmpty();
    if (!quietly) m_accountHistory = u"reading"_s;
    emit accountHistoryChanged();
    auto call = QDBusMessage::createMethodCall(u"app.kumori.Kumori.Account"_s, u"/"_s, u"app.kumori.Kumori.Account"_s, display.isEmpty() ? u"Read"_s : u"SignIn"_s);
    if (!display.isEmpty()) call << display;
    const int epoch = m_epoch, serial = ++m_accountCall;
    auto* w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, display.isEmpty() ? 90000 : 20 * 60000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, epoch, serial, quietly] {
        w->deleteLater();
        if (epoch != m_epoch || serial != m_accountCall) return;
        const QDBusPendingReply<QString> r = *w;
        if (r.isError()) qCInfo(playtimeLog).noquote() << "account list:" << r.error().name();
        heardFromHelper(r.isError() ? J() : J::parse(r.value().toUtf8()), quietly);
    });
}

void AppModel::findHelper()
{
    auto* w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"ListActivatableNames"_s)), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QStringList> r = *w;
        const bool there = !r.isError() && r.value().contains(u"app.kumori.Kumori.Account");
        if (there ? m_accountHistory != u"none" && m_accountHistory != u"missing" : m_accountHistory == u"missing") return;
        m_accountHistory = !there ? u"missing"_s : m_settings->value("accountHistory").toBool() ? u"ok"_s : u"sign-in"_s;
        emit accountHistoryChanged();
    });
}
#else
void AppModel::readAccountHistory() { findPlayed(); }
void AppModel::signInToAccount(const QString&) {}
QString AppModel::accountDisplay() const { return {}; }
void AppModel::endAccountSignIn() {}
void AppModel::askHelper(const QString&) {}
bool AppModel::canReadAccount() const { return false; }
void AppModel::renewAccount() {}
void AppModel::findHelper() {}
#endif

// A list that was read before stays, whatever comes of reading it again.
void AppModel::heardFromHelper(const J& j, bool quietly)
{
    const QString state = j["state"].string();
    const auto list = playtime::parse(j);
    qCInfo(playtimeLog).noquote() << "account list:" << state << j["why"].string() << "|" << list.size() << "sessions";
    m_accountHistoryAt = now();
    if (state == u"ok") {
        m_settings->keep("accountHistory", true);
        m_settings->keep("accountReadAt", now());
        m_history = PlayHistory::account(list);
        m_historyChecked = true;
        emit historyChanged();
        findPlayed();
        m_accountHistory = state;
    } else if (state == u"sign-in") {
        m_accountHistory = m_settings->value("accountHistory").toBool() ? u"expired"_s : state;
    } else if (state == u"closed") {
        // It was asked to stop, for a sign-in.
    } else if (!m_settings->value("accountReadAt").toDateTime().isValid() && quietly) {
        m_settings->keep("accountReadAt", now()); // counted from here
    } else if (!quietly || (m_accountHistory == u"ok" && m_settings->value("accountReadAt").toDateTime().daysTo(now()) >= 3)) {
        // One quiet failure is nobody's concern, three days of them are.
        // With no reason given it was not NVIDIA that failed, but the helper.
        const QString why = j["why"].string();
        m_accountHistory = why.isEmpty() || why.startsWith(u"the window") ? u"broken"_s : u"error"_s;
    }
    emit accountHistoryChanged();
}

QString AppModel::playedLine(const Game& g) const
{
    QDateTime at = g.lastPlayed();
    const auto known = m_history.last.value(playtime::key(g.title));
    if (known.isValid() && (!at.isValid() || known > at)) at = known;
    if (!at.isValid()) return u"Not played yet"_s;
    const QDate day = at.toLocalTime().date(), today = QDate::currentDate();
    const auto days = day.daysTo(today);
    if (days <= 0) return u"Played today"_s;
    if (days == 1) return u"Played yesterday"_s;
    if (days < 7) return u"Played on %1"_s.arg(QLocale().dayName(day.dayOfWeek()));
    if (day.year() == today.year()) return u"Played on %1"_s.arg(QLocale().toString(day, u"d MMMM"_s));
    return u"Played in %1"_s.arg(QLocale().toString(day, u"MMMM yyyy"_s));
}

QString AppModel::hoursLine(const Game& g) const
{
    const int s = std::max(m_history.seconds.value(playtime::key(g.title)), m_settings->value("streamed").toMap().value(g.id).toInt());
    const QString store = m_settings->storeShortName(g);
    if (s < 60) return store.isEmpty() ? QString() : u"On %1"_s.arg(store);
    const int hours = s / 3600;
    const QString t = hours >= 1 ? u"%1 %2"_s.arg(QLocale().toString(hours), hours == 1 ? u"hour"_s : u"hours"_s)
                                 : u"%1 %2"_s.arg(s / 60).arg(s / 60 == 1 ? u"minute"_s : u"minutes"_s);
    return store.isEmpty() ? t : u"%1 on %2"_s.arg(t, store);
}

Game AppModel::gameTitled(const QString& title) const
{
    const QString key = playtime::key(title);
    for (const auto& g : m_library) if (playtime::key(g.title) == key) return g;
    return m_elsewhere.value(key);
}

// A game can be played and then leave the library. Its picture and page are looked up by its title.
QCoro::Task<void> AppModel::findPlayed()
{
    if (!m_signedIn || !m_loaded || m_fixtures) co_return;
    QStringList titles;
    for (const auto& t : m_history.games) {
        if (titles.size() >= 24) break;
        if (gameTitled(t.title).valid() || m_elsewhere.contains(t.key)) continue;
        m_elsewhere.insert(t.key, {});
        titles << t.title;
    }
    const int epoch = m_epoch;
    bool any = false;
    for (const QString& title : titles) {
        const QString key = playtime::key(title);
        try {
            const QString token = co_await serviceToken();
            if (m_vpc.isEmpty()) m_vpc = (co_await nvidia::serverInfo(m_base, token)).vpcId;
            const auto found = co_await nvidia::search(token, m_vpc, title);
            if (epoch != m_epoch) co_return;
            for (const auto& g : found) if (playtime::key(g.title) == key) { m_elsewhere[key] = g; break; }
            any = any || m_elsewhere[key].valid();
        } catch (const ApiError&) {
            if (epoch != m_epoch) co_return;
            m_elsewhere.remove(key);
        }
    }
    if (any) emit historyChanged();
}

QVariantMap AppModel::playSummary() const
{
    const QDateTime since = QDateTime::currentDateTimeUtc().addDays(-30);
    double used = 0;
    for (const auto& s : m_history.sessions) if (s.startDate >= since) used += s.seconds;
    // The list has every device once the account's own was read, and else only what was played here.
    const bool whole = m_accountHistory == u"ok" || m_settings->value("accountHistory").toBool() || std::ranges::any_of(m_history.sessions, [](const auto& s) { return !s.own; });
    QVariantMap out{{u"used"_s, playtime::label(used)}, {u"whole"_s, whole}};
    // The membership's hours always count every device.
    if (const auto left = secondsLeft(); left && std::isfinite(*left) && m_membership->hoursTotal) {
        const double all = *m_membership->hoursTotal * 3600, gone = std::max(0.0, all - *left);
        out[u"month"_s] = playtime::label(gone);
        out[u"all"_s] = playtime::label(all);
        out[u"share"_s] = std::clamp(gone / std::max(all, 1.0), 0.0, 1.0);
    }
    return out;
}

QString AppModel::bestStream() const
{
    if (!m_membership || m_membership->modes.isEmpty()) return {};
    const auto& best = m_membership->modes.first();
    return u"%1 at %2 fps"_s.arg(linesName(best.height)).arg(best.fps);
}

QVariantList AppModel::playedGames() const
{
    QVariantList out;
    const double most = m_history.games.isEmpty() ? 1 : std::max(1, m_history.games.first().seconds);
    for (const auto& t : m_history.games)
        out << QVariantMap{{u"title"_s, t.title}, {u"time"_s, playtime::label(t.seconds)}, {u"share"_s, t.seconds / most}, {u"count"_s, t.count}, {u"art"_s, gameTitled(t.title).thumb()}};
    return out;
}

// The sessions by week, newest first and only those with any, and in each its seven days with their
// games: one left and gone back to is several sessions of it.
QVariantList AppModel::playedWeeks() const
{
    QVariantList out;
    const QLocale here;
    const QDate today = QDate::currentDate();
    const auto clock = [&](const QDateTime& t) { return here.toString(t.time(), QLocale::ShortFormat); };
    const auto length = [](int seconds) { return playtime::label(std::max(seconds, 1)); };
    const auto monday = [&](QDate d) { return d.addDays(-((d.dayOfWeek() - int(here.firstDayOfWeek()) + 7) % 7)); }; // or whichever it begins with
    const auto dated = [&](QDate d) { return here.toString(d, d.year() == today.year() ? u"d MMMM"_s : u"d MMMM yyyy"_s); };
    const auto& all = m_history.sessions;
    for (qsizetype i = 0; i < all.size();) {
        const QDate first = monday(all[i].startDate.toLocalTime().date());
        QVariantList days;
        for (int n = 0; n < 7; ++n) {
            const QDate day = first.addDays(n);
            days << QVariantMap{{u"id"_s, day.toString(Qt::ISODate)}, {u"short"_s, here.standaloneDayName(day.dayOfWeek(), QLocale::ShortFormat)}, {u"seconds"_s, 0}, {u"games"_s, QVariantList()}};
        }
        int inWeek = 0, most = 0;
        while (i < all.size()) {
            const QDate day = all[i].startDate.toLocalTime().date();
            if (monday(day) != first) break;
            QStringList order;
            QHash<QString, QList<const PlayedSession*>> games;
            int whole = 0;
            for (; i < all.size() && all[i].startDate.toLocalTime().date() == day; ++i) {
                const QString key = playtime::key(all[i].title);
                if (!games.contains(key)) order << key;
                games[key] << &all[i];
                whole += all[i].seconds;
            }
            QVariantList rows;
            for (const auto& key : order) {
                const auto& of = games[key];
                int seconds = 0;
                QVariantList parts;
                for (const auto* s : of) {
                    seconds += s->seconds;
                    parts << QVariant(QStringList{clock(s->startDate.toLocalTime()), length(s->seconds)});
                }
                const auto from = of.last()->startDate.toLocalTime(), till = of.first()->startDate.toLocalTime().addSecs(of.first()->seconds);
                rows << QVariantMap{{u"id"_s, day.toString(Qt::ISODate) + key}, {u"title"_s, of.first()->title}, {u"time"_s, length(seconds)}, {u"parts"_s, parts},
                    {u"when"_s, u"%1 to %2"_s.arg(clock(from), clock(till))}, {u"art"_s, gameTitled(of.first()->title).thumb()}};
            }
            const auto ago = day.daysTo(today);
            const int at = int(first.daysTo(day));
            auto about = days[at].toMap();
            about[u"title"_s] = ago == 0 ? u"Today"_s : ago == 1 ? u"Yesterday"_s : here.standaloneDayName(day.dayOfWeek()) + u' ' + dated(day);
            about[u"time"_s] = length(whole);
            about[u"seconds"_s] = std::max(whole, 1);
            about[u"games"_s] = rows;
            days[at] = about;
            inWeek += whole;
            most = std::max(most, whole);
        }
        const auto ago = first.daysTo(monday(today)) / 7;
        const QDate last = first.addDays(6);
        const QString title = ago <= 0 ? u"This Week"_s : ago == 1 ? u"Last Week"_s : u"%1 to %2"_s.arg(first.month() == last.month() ? QString::number(first.day()) : here.toString(first, u"d MMMM"_s), dated(last));
        out << QVariantMap{{u"id"_s, first.toString(Qt::ISODate)}, {u"title"_s, title}, {u"time"_s, length(inWeek)}, {u"most"_s, most}, {u"days"_s, days}};
    }
    return out;
}

} // namespace kumori
