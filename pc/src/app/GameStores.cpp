#include "app/GameStores.h"

#include "app/AppModel.h"

#include <QCoroTimer>
#include <QDesktopServices>
#include <QLocale>

#include <algorithm>
#include <chrono>

namespace kumori {

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

GameStores::GameStores(AppModel* app) : QObject(app), m_app(app) {}

const stores::Link* GameStores::find(const QString& store) const
{
    const auto l = std::ranges::find(m_links, store, &stores::Link::code);
    return l == m_links.end() ? nullptr : &*l;
}

static QString dayOf(const QDateTime& at)
{
    const QDate day = at.toLocalTime().date(), today = QDate::currentDate();
    if (day == today) return u"today at %1"_s.arg(QLocale().toString(at.toLocalTime().time(), QLocale::ShortFormat));
    if (day.daysTo(today) == 1) return u"yesterday"_s;
    return u"on %1"_s.arg(QLocale().toString(day, day.year() == today.year() ? u"d MMMM"_s : u"d MMMM yyyy"_s));
}

QString GameStores::about(const stores::Link& l) const
{
    using Link = stores::Link;
    if (l.state == Link::State::Apart) return !l.links ? u"Kumori can\u2019t connect this one. Connect it in GeForce NOW"_s : l.syncs ? QString() : u"Signs you in when you play. Its games aren\u2019t synced"_s;
    if (l.state == Link::State::Expired) return u"The connection has expired. Connect again to keep it working"_s;
    if (l.sync == Link::Sync::NoProfile) return u"There is no profile on %1 yet. Create one there, then sync again"_s.arg(l.name);
    if (l.sync == Link::Sync::Private) return u"Your games can\u2019t be read. Make your profile and game details public on %1, then sync again"_s.arg(l.name);
    if (l.sync == Link::Sync::Failed) return u"The last sync didn\u2019t work"_s;
    QStringList out;
    if (!l.account.isEmpty()) out << l.account;
    if (l.games) out << (*l.games == 1 ? u"1 game"_s : u"%1 games"_s.arg(QLocale().toString(*l.games)));
    if (l.synced.isValid()) out << u"synced "_s + dayOf(l.synced);
    return out.isEmpty() ? u"Connected"_s : out.join(u", "_s);
}

QVariantList GameStores::list() const
{
    QVariantList out;
    for (const auto& l : m_links) {
        const bool busy = l.code == m_store;
        out << QVariantMap{{u"code"_s, l.code}, {u"name"_s, l.name}, {u"connected"_s, l.state != stores::Link::State::Apart}, {u"expired"_s, l.state == stores::Link::State::Expired},
                           {u"account"_s, l.account}, {u"about"_s, about(l)}, {u"links"_s, l.links}, {u"syncs"_s, l.syncs}, {u"doing"_s, busy ? m_doing : QString()}, {u"problem"_s, m_problems.value(l.code)}};
    }
    return out;
}

void GameStores::doing(const QString& store, const QString& what, const QString& problem)
{
    m_store = what.isEmpty() ? QString() : store;
    m_doing = what;
    if (problem.isEmpty()) m_problems.remove(store);
    else m_problems.insert(store, problem);
    emit changed();
}

void GameStores::reset()
{
    ++m_run;
    ++m_account;
    delete m_signIn;
    m_state = u"unread"_s;
    m_links.clear();
    m_problems.clear();
    m_store.clear();
    m_doing.clear();
    emit changed();
}

void GameStores::read()
{
    if (m_fixture || m_state == u"reading" || !m_app->signedIn()) return;
    readNow();
}

QCoro::Task<void> GameStores::readNow()
{
    const int account = m_account;
    const bool had = !m_links.isEmpty();
    if (!had) {
        m_state = u"reading"_s;
        emit changed();
    }
    QString state = u"ready"_s;
    try {
        const auto links = co_await stores::read(co_await m_app->serviceToken());
        if (account != m_account) co_return;
        m_links = links;
    } catch (const ApiError&) {
        state = had ? u"ready"_s : u"failed"_s;
    }
    if (account != m_account) co_return;
    m_state = state;
    emit changed();
}

void GameStores::connectTo(const QString& store)
{
    const auto* l = find(store);
    if (!l || !m_doing.isEmpty()) return;
    if (!l->links) {
        QDesktopServices::openUrl(QUrl(u"https://play.geforcenow.com/"_s));
        return;
    }
    doing(store, u"opening"_s);
    if (!m_fixture) openSignIn(store, ++m_run);
}

void GameStores::cancel()
{
    if (m_doing != u"browser" && m_doing != u"opening") return;
    ++m_run;
    delete m_signIn;
    doing(m_store, {});
}

QCoro::Task<void> GameStores::openSignIn(QString store, int run)
{
    m_signIn = new StoreSignIn(store, this);
    if (!m_signIn->listen()) {
        delete m_signIn;
        doing(store, {}, u"Another program is in the way of the sign-in. Close other GeForce NOW windows and try again"_s);
        co_return;
    }
    QString problem;
    QUrl page;
    try {
        page = co_await stores::signInPage(co_await m_app->serviceToken(), store, m_signIn->address());
    } catch (const ApiError& e) {
        problem = e.message();
    }
    if (run != m_run) co_return;
    if (problem.isEmpty() && !QDesktopServices::openUrl(page)) problem = u"Kumori couldn\u2019t open your browser"_s;
    if (!problem.isEmpty()) {
        delete m_signIn;
        doing(store, {}, problem);
        co_return;
    }
    connect(m_signIn, &StoreSignIn::done, this, [this, store, run](bool worked) {
        if (run != m_run) return;
        m_signIn->deleteLater();
        if (worked) syncNow(store, run, true);
        else doing(store, {}, u"The sign-in didn\u2019t work. Try again"_s);
    });
    connect(m_signIn, &StoreSignIn::tooLate, this, [this, store, run] {
        if (run != m_run) return;
        m_signIn->deleteLater();
        doing(store, {}, u"The sign-in took too long. Try again"_s);
    });
    doing(store, u"browser"_s);
}

void GameStores::sync(const QString& store)
{
    if (!find(store) || !m_doing.isEmpty()) return;
    if (m_fixture) return doing(store, u"syncing"_s);
    syncNow(store, ++m_run, false);
}

// Asks for it, and looks now and then whether it has come through.
QCoro::Task<void> GameStores::syncNow(QString store, int run, bool justConnected)
{
    doing(store, u"syncing"_s);
    const auto* before = find(store);
    const QDateTime was = before ? before->synced : QDateTime();
    QString problem;
    try {
        if (justConnected) co_await readNow();
        if (run != m_run) co_return;
        const auto* l = find(store);
        if (l && l->syncs) {
            co_await stores::sync(co_await m_app->serviceToken(), store);
            for (int i = 0; i < 20; ++i) {
                co_await QCoro::sleepFor(3s);
                if (run != m_run) co_return;
                co_await readNow();
                if (run != m_run) co_return;
                l = find(store);
                if (!l || (l->synced.isValid() && l->synced != was)) break;
            }
        }
    } catch (const ApiError& e) {
        problem = e.message();
    }
    if (run != m_run) co_return;
    co_await m_app->refreshLibrary(true);
    if (run == m_run) doing(store, {}, problem);
}

void GameStores::leave(const QString& store)
{
    if (!find(store) || !m_doing.isEmpty()) return;
    doing(store, u"leaving"_s);
    if (!m_fixture) leaveNow(store, ++m_run);
}

QCoro::Task<void> GameStores::leaveNow(QString store, int run)
{
    QString problem;
    try {
        co_await stores::disconnect(co_await m_app->serviceToken(), store);
        if (run != m_run) co_return;
        co_await readNow();
        if (run != m_run) co_return;
        co_await m_app->refreshLibrary(true);
    } catch (const ApiError& e) {
        problem = e.message();
    }
    if (run == m_run) doing(store, {}, problem);
}

void GameStores::showFixture(const QString& state, const QList<stores::Link>& links)
{
    m_fixture = true;
    m_state = state;
    m_links = links;
    emit changed();
}

} // namespace kumori
