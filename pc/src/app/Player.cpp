#include "app/Player.h"

#include "core/Thread.h"
#include "stream/media/Hardware.h"

#include "input/StreamInput.h"
#include "stream/media/AudioOut.h"
#include "stream/media/PictureFeed.h"

#include <QCoroFuture>
#include <QCoroTimer>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#endif
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QScreen>

#include <chrono>

Q_LOGGING_CATEGORY(playerLog, "kumori.player")

namespace kumori {

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;


// Counted up whenever the native route changes, so that one it has failed with is tried again.
static const QString NativeRoute = QStringLiteral("6");

// What the service calls a game that is being updated. It also says so for a moment when it is not.
static constexpr int Updating = 41;

static bool wantsNative(const Mode& m)
{
    static const bool web = qgetenv("KUMORI_ROUTE") == "web"; // for looking at the browser route where native works
    return !web && (m.height > 1080 || m.fps > 60 || m.width > 1920);
}

#ifdef Q_OS_LINUX
// Most desktops keep better priorities from ordinary programs, but give a few to those that ask.
static void askDesktop(int process, int thread, int nice)
{
    auto call = QDBusMessage::createMethodCall(u"org.freedesktop.portal.Desktop"_s, u"/org/freedesktop/portal/desktop"_s, u"org.freedesktop.portal.Realtime"_s, u"MakeThreadHighPriorityWithPID"_s);
    call << quint64(process) << quint64(thread) << nice;
    QDBusConnection::sessionBus().send(call);
}
#endif

Player::Player(AppModel* app, Settings* settings, Pads* pads, QObject* parent)
    : QObject(parent), m_app(app), m_settings(settings), m_pads(pads), m_feed(std::make_shared<PictureFeed>()), m_ads(new AdBreak(settings, this))
{
#ifdef Q_OS_LINUX
    askToHurry = askDesktop;
#endif
    m_clock.start();
    m_watchdog.setSingleShot(true);
    m_ticker.setInterval(1000);
    connect(&m_ticker, &QTimer::timeout, this, &Player::tick);
    connect(&m_watchdog, &QTimer::timeout, this, [this] {
        if (m_phase != Phase::Connecting || !m_engine) return;
        const auto s = m_engine->stats();
        if (!m_engine->answered()) end(u"The rig didn\u2019t answer. Try again in a moment."_s, u"no answer in time"_s, true);
        else if (s.packetsReceived == 0) end(u"The rig started the stream, but no video arrived. Your network may be blocking it."_s, u"no packets"_s, true);
        else end(u"The rig started the stream, but no picture arrived. Try again."_s, u"%1 packets, %2 decoded"_s.arg(s.packetsReceived).arg(s.framesDecoded), true);
    });
    connect(m_pads, &Pads::menuAsked, this, [this] {
        if (m_phase == Phase::Live && !m_menuOpen) setMenuOpen(true);
    });
    connect(m_pads, &Pads::activity, this, &Player::touched);
    connect(m_app, &AppModel::accountChanged, this, &Player::planChanged);
    connect(this, &Player::phaseChanged, m_app, [this] { m_app->setPlaying(active()); });
    connect(m_settings, &Settings::modeChanged, this, &Player::planChanged);
    connect(m_pads, &Pads::notice, this, [this](const QString& t) { if (m_phase == Phase::Live) emit notice(t); });
}

Player::~Player()
{
    if (m_cloud) m_cloud->cancel();
    delete m_engine;
}

void Player::setPhase(Phase p, const QString& message, int queue, int setupMs)
{
    if (p == m_phase && message == m_message && queue == m_queue && setupMs == m_setupMs) return;
    m_setupMs = setupMs;
    m_phase = p;
    m_message = message;
    m_queue = queue;
    if (p != Phase::Ended) m_failed = m_takenOver = false;
    // Quiet and gone before the page is told, as the game may be next on it.
    if (p != Phase::Queued && p != Phase::Starting) m_ads->stop();
    const bool waited = std::exchange(m_inLine, p == Phase::Queued);
    emit phaseChanged();
    if (waited && (p == Phase::Starting || p == Phase::Connecting)) emit queueOver();
}

// The steps of a launch, for the log and the details on the error page. Only fixed words, sizes
// and codes go in here, never an address, an id or anything from the account.
void Player::note(const QString& stage, const QString& detail)
{
    if (m_trace.size() > 200) return;
    const QString line = u"%1s  %2%3"_s.arg(m_clock.elapsed() / 1000.0, 6, 'f', 2).arg(stage, detail.isEmpty() ? QString() : u"  "_s + detail);
    m_trace << line;
    qCInfo(playerLog).noquote() << line;
}

void Player::setDisplay(QSize pixels, double hz)
{
    if (!pixels.isEmpty()) m_displaySize = pixels;
    disconnect(m_refresh);
    if (auto* screen = m_input ? m_input->screen() : nullptr)
        m_refresh = connect(screen, &QScreen::refreshRateChanged, this, &Player::setRefresh);
    setRefresh(hz);
    emit planChanged();
}

void Player::setRefresh(double hz)
{
    if (hz <= 1 || hz == m_displayHz) return;
    m_displayHz = hz;
    if (m_asked.valid()) m_feed->setPace(m_asked.fps, hz);
}

// ---- What to ask for ----

// The lines and rate from Settings, as wide as the display is.
Mode Player::chosen() const
{
    const int lines = m_settings->lines();
    const double shape = double(m_displaySize.width()) / std::max(1, m_displaySize.height());
    int width = lines * 16 / 9;
    if (std::abs(shape - 1.6) < 0.03) width = lines * 16 / 10;
    else if (shape > 2.2 && shape < 2.5) width = lines == 1080 ? 2560 : lines == 1440 ? 3440 : 3840;
    else if (shape >= 3.4) width = lines * 32 / 9;
    int height = lines;
    if (shape > 2.2 && shape < 2.5 && lines >= 2160) height = 1600;
    return {width / 2 * 2, height, m_settings->fps()};
}

Mode Player::target()
{
    if (m_safe) return {1920, 1080, 60};
    const Mode want = chosen(), got = plan::fit(m_app->membership(), want);
    if (got.height >= want.height && got.fps >= want.fps) return got;
    // Settings says so all the time, so here once is enough for each plan and setting.
    const QString about = u"%1 %2 %3"_s.arg(m_app->tier()).arg(want.height).arg(want.fps);
    if (m_app->plan() != plan::State::Known) m_pending = u"Kumori couldn\u2019t read your membership, so you\u2019re playing in %1"_s.arg(modeName(got));
    else if (m_settings->value("planSaid").toString() != about) {
        m_settings->keep("planSaid", about);
        m_pending = u"Your %1membership goes up to %2"_s.arg(m_app->tier().isEmpty() ? QString() : m_app->tier() + u' ', modeName(got));
    }
    return got;
}

QString Player::heldTo() const
{
    if (m_app->planState() == u"unknown") return {}; // still being read
    const Mode want = chosen(), got = plan::fit(m_app->membership(), want);
    return got.height >= want.height && got.fps >= want.fps ? QString() : modeName(got);
}

std::shared_ptr<Cloudmatch> Player::newCloud()
{
    QPointer<AppModel> app = m_app;
    return std::make_shared<Cloudmatch>(
        [app](bool force) -> QCoro::Task<QString> {
            if (!app) throw Cancelled();
            co_return co_await app->serviceToken(force);
        },
        m_settings->stableId("clientId"), m_app->deviceId());
}

// How a session was started is kept with it, so picking it up again asks for the same way in and
// the same mode.
void Player::remember(const CloudSession& s)
{
    auto all = m_settings->value("sessions").toMap();
    all[s.id] = QVariantList{routeName(m_route), m_asked.width, m_asked.height, m_asked.fps, QDateTime::currentSecsSinceEpoch(), Cloudmatch::hostOf(s.controlBase)};
    while (all.size() > 20) {
        auto oldest = all.begin();
        for (auto it = all.begin(); it != all.end(); ++it) if (it->toList().value(4).toLongLong() < oldest->toList().value(4).toLongLong()) oldest = it;
        all.erase(oldest);
    }
    m_settings->keep("sessions", all);
}

ActiveSession Player::placed(ActiveSession a) const
{
    a.hosts << m_settings->value("sessions").toMap().value(a.sessionId).toList().value(5).toString();
    for (const QString& p : m_app->places()) a.hosts << Cloudmatch::hostOf(p);
    return a;
}

std::optional<std::pair<Route, Mode>> Player::recall(const QString& id) const
{
    const auto p = m_settings->value("sessions").toMap().value(id).toList();
    const auto route = routeNamed(p.value(0).toString());
    const Mode m{p.value(1).toInt(), p.value(2).toInt(), p.value(3).toInt()};
    if (!route || !m.valid()) return std::nullopt;
    return std::pair(*route, m);
}

// The most GeForce NOW sends at a size, whatever the plan.
static int fastest(int lines) { return lines > 1440 ? 120 : lines > 1080 ? 240 : 360; }

bool Player::modeAllowed(int lines, int fps) const
{
    return fps <= fastest(lines) && plan::mode(m_app->membership(), lines, fps);
}

QString Player::lockedNote() const { return m_app->plan() == plan::State::Unknown ? u"Membership unknown"_s : u"Not in your plan"_s; }

QString Player::modeNote(int lines, int fps) const
{
    if (!modeAllowed(lines, fps)) {
        // It may be there with a smaller picture.
        for (int l : {1440, 1080, 720}) if (l < lines && modeAllowed(l, fps)) return u"Up to %1"_s.arg(linesName(l));
        return lockedNote();
    }
    const int hz = int(std::lround(m_displayHz));
    if (fps > hz + 1) return u"Shown at %1 Hz"_s.arg(hz);
    if (m_displaySize.height() < lines) return u"Shown at %1"_s.arg(linesName(m_displaySize.height()));
    return {};
}

bool Player::framesAllowed(const QString& frames) const { return plan::frames(m_app->membership(), frames); }

bool Player::hdrAllowed() const { return plan::hdr(m_app->membership()); }

int Player::rateFor(int lines, int fps) const
{
    for (int r : {360, 240, 120}) if (r <= fps && modeAllowed(lines, r)) return r;
    return 60;
}

// What NVIDIA's app calls its modes, for the display Kumori is on and what the plan has.
QVariantMap Player::streamFor(const QString& mode) const
{
    const auto lines = [&](int most) {
        for (int n : {2160, 1440, 1080}) if (n <= most && n <= m_displaySize.height() && modeAllowed(n, 60)) return n;
        return 720;
    };
    const auto make = [&](int lines, int fps, int mbps, bool fine, bool finer, bool hdr = false) {
        return QVariantMap{{u"lines"_s, lines}, {u"fps"_s, rateFor(lines, fps)}, {u"bitrate"_s, mbps}, {u"codec"_s, u"auto"_s}, {u"upscaling"_s, fine ? u"enhanced"_s : u"standard"_s}, {u"hudSharpness"_s, finer}, {u"hdr"_s, hdr}, {u"reflex"_s, true}};
    };
    if (mode == u"competitive") return make(lines(1080), 360, 0, false, false);
    if (mode == u"cinematic") return make(lines(2160), 120, 100, true, true, m_displayHdr && hdrAllowed());
    if (mode == u"saver") return make(720, 60, 12, true, false);
    return make(lines(2160), std::max(60, int(std::lround(m_displayHz)) + 1), 0, true, false);
}

void Player::useMode(const QString& mode) { m_settings->useStream(mode, streamFor(mode)); }

QVariantMap Player::modeFor(const Game& g) const
{
    if (const auto s = m_app->sessionFor(g)) {
        if (const auto known = recall(s->sessionId)) return {{u"lines"_s, linesName(known->second.height)}, {u"fps"_s, known->second.fps}};
    }
    const Mode want = chosen(), got = plan::fit(m_app->membership(), want);
    if (m_app->planState() == u"unknown" || (got.height >= want.height && got.fps >= want.fps)) return {{u"lines"_s, linesName(m_settings->lines())}, {u"fps"_s, m_settings->fps()}};
    return {{u"lines"_s, linesName(got.height)}, {u"fps"_s, got.fps}};
}

// ---- Starting ----

void Player::play(const Game& g)
{
    if (!g.valid()) return;
    if (m_phase != Phase::None && m_phase != Phase::Ended) return;
    if (m_phase == Phase::Ended) finish();
    m_trace.clear();
    m_clock.restart();
    note(u"play"_s);
    if (const auto running = m_app->sessionFor(g)) resume(*running, g);
    else start(g);
}

void Player::begin(const Game& g, Obtain obtain)
{
    stopEngine();
    if (m_cloud) m_cloud->cancel();
    m_ads->stop();
    if (m_game != g) {
        m_game = g;
        emit gameChanged();
    }
    m_stats = {};
    m_answered = false;
    m_sizeChecks = 0;
    m_liveSince = {};
    setMenuOpen(false);
    emit statsChanged();
    m_cloud = newCloud();
    work(++m_run, std::move(obtain));
}

QCoro::Task<void> Player::work(int run, Obtain obtain)
{
    const auto cm = m_cloud;
    QString words, detail;
    bool another = false;
    try {
        // The old stream's goodbye has to reach the rig before anything is claimed again, or it
        // lands after the claim and ends the new stream.
        if (m_closing.isValid()) {
            const auto closing = m_closing;
            for (int i = 0; i < 80 && !closing.isFinished(); ++i) co_await QCoro::sleepFor(50ms);
            if (m_closedAt.isValid() && m_closedAt.elapsed() < 1500) co_await QCoro::sleepFor(std::chrono::milliseconds(1500 - m_closedAt.elapsed()));
            if (run != m_run) co_return;
            m_closing = {};
        }
        const auto s = co_await obtain(cm, run);
        if (run != m_run) co_return;
        m_session = s;
        remember(s);
        connectTo(s);
        co_return;
    } catch (const Cancelled&) {
        co_return;
    } catch (const SessionError& e) {
        words = e.message();
        detail = u"status %1, http %2"_s.arg(e.statusCode()).arg(e.code());
        // Only an answer from the session service says anything about how the rig was asked for.
        // With the network down, another way in is only a worse picture.
        another = !e.ended() && e.statusCode() != SessionError::BrowserAds;
        if (plan::refusal(e.statusCode()) && run == m_run) {
            m_notEntitled = true;
            words = plan::refused(m_app->plan(), m_app->tier(), m_plainRefused) + u" (Error %1)"_s.arg(e.statusCode());
        }
        if (e.ended() && run == m_run && m_resumed) {
            // Try Again starts the game afresh instead of asking for the same session.
            m_session = {};
            m_resumed.reset();
        }
    } catch (const ApiError& e) {
        words = e.message();
        detail = u"http %1"_s.arg(e.code());
    }
    if (run == m_run) end(words, detail, true, another);
}

void Player::start(const Game& g)
{
    m_resumed.reset();
    m_pickedUp = false;
    if (!m_waysTried) m_way = m_settings->value("nativeWay").toInt() % EngineConfig::Ways;
    m_claimed = false;
    m_route = Route::Web;
    m_fresh = false;
    m_known.clear();
    for (const auto& s : m_app->sessions()) m_known.insert(s.sessionId);
    if (m_session.valid()) m_known.insert(m_session.id);
    m_session = {};
    m_worked.reset();
    m_routeHealth = {};
    m_playingSince = m_sessionSince = m_sessionEnds = {};
    m_endMark = 0;
    setPhase(Phase::Starting, m_app->isEnding() ? u"Finishing your last session"_s : u"Requesting a rig"_s);
    begin(g, [this, g](std::shared_ptr<Cloudmatch> cm, int run) { return obtainFresh(cm, run, g); });
}

QCoro::Task<CloudSession> Player::obtainFresh(std::shared_ptr<Cloudmatch> cm, int run, Game g)
{
    // A session ended a moment ago counts against the account until the server lets it go.
    for (int i = 0; i < 300 && m_app->isEnding(); ++i) {
        setPhase(Phase::Starting, u"Finishing your last session"_s);
        co_await QCoro::sleepFor(100ms); // asks nobody anything
        if (!m_app->isEnding()) co_await QCoro::sleepFor(500ms); // off NVIDIA's list, but it may still count for a moment
        if (run != m_run) throw Cancelled();
    }
    setPhase(Phase::Starting, u"Requesting a rig"_s);
    // Without the plan only the least can be asked for, so it is read first where it wasn't.
    if (m_app->plan() != plan::State::Known) {
        co_await m_app->refreshMembership();
        if (run != m_run) throw Cancelled();
    }
    m_notEntitled = m_plainRefused = false;
    const Mode t = target();
    const Variant* v = m_settings->variantFor(g);
    LaunchRequest ask;
    ask.appId = v ? v->id : g.id;
    ask.title = g.title;
    ask.accountLinked = v ? v->owned : true;
    if (!m_safe) ask.dlss = dlssInPlan();
    ask.reflex = m_reflex = m_settings->reflex();
    ask.saveSettings = m_settings->saveGameSettings() && keepingAllowed();
    ask.finerHud = m_settings->hudSharpness() && finerHudAllowed();
    ask.audioChannels = speakers();
    ask.controllers = padBitmap(m_pads->connected());
    ask.gamepad = m_pads->leading() && m_pads->connected();

    CloudSession s;
    const bool native = wantsNative(t) || wantsHdr(t);
    // Where the native connection brought no picture, it is left alone for a week or until it has
    // changed. Trying it costs a second rig every time.
    if (m_settings->nativeFailedIn() == NativeRoute && m_settings->nativeFailedAt().daysTo(QDateTime::currentDateTimeUtc()) < 7) m_noNative = true;
    if (native && !m_noNative) {
        auto modes = ladder::native(t);
        if (m_nativeCeiling) modes.removeIf([&](const Mode& m) { return m.height > m_nativeCeiling; });
        ask.route = Route::Native;
        ask.tenBit = wantsDeep(t);
        ask.hdr = wantsHdr(t);
        try {
            s = co_await tryLadder(cm, run, ask, modes);
        } catch (const SessionError& e) {
            if (run != m_run || e.refusal() == Refusal::Account || e.statusCode() == Updating) throw;
            m_noNative = true;
        }
    }
    if (!s.valid()) {
        ask.route = Route::Web;
        ask.tenBit = ask.hdr = false;
        ask.audioChannels = 2;
        s = co_await tryLadder(cm, run, ask, ladder::web(t));
    }
    if (m_asked.height < t.height || m_asked.fps < t.fps) m_pending = u"%1 didn\u2019t start for this game, so you\u2019re playing in %2"_s.arg(modeName(t), modeName(m_asked));
    m_session = s;
    emit phaseChanged();
    co_return co_await waitForSeat(cm, run, s);
}

// The rig's graphics card, as a person would write it.
QString Player::rig() const
{
    return rigName(m_session.gpu);
}

QString Player::region() const
{
    for (const auto& r : m_app->regions()) if (const auto about = r.toMap(); !m_place.isEmpty() && about[u"url"_s] == m_place) return about[u"name"_s].toString();
    return {};
}

QCoro::Task<CloudSession> Player::tryLadder(std::shared_ptr<Cloudmatch> cm, int run, LaunchRequest ask, QList<Mode> modes)
{
    const QStringList places = m_app->places();
    int at = 0;
    std::optional<SessionError> last;
    int again = 0;
    for (int i = 0; i < modes.size(); ++i) {
        if (run != m_run) throw Cancelled();
        ask.mode = modes[i];
        if (last) setPhase(Phase::Starting, u"Trying %1"_s.arg(modeName(ask.mode)));
        std::chrono::milliseconds extra{0};
        note(u"ask"_s, u"%1, %2"_s.arg(modeName(ask.mode), routeName(ask.route)));
        try {
            const auto s = co_await cm->create(places[at], ask);
            if (run != m_run) {
                // Called off while the request was on its way, but the rig was made anyway. Give it
                // back, or it would block the next launch. Nothing else is noted: another launch
                // may have begun meanwhile.
                endForSure(s.id, newCloud(), {s.controlBase, places[at]});
                throw Cancelled();
            }
            m_route = ask.route;
            m_place = places[at];
            m_asked = ask.mode;
            m_fresh = true;
            note(u"accepted"_s);
            co_return s;
        } catch (const SessionError& e) {
            if (run != m_run) throw Cancelled();
            note(u"refused"_s, u"status %1, http %2"_s.arg(e.statusCode()).arg(e.code()));
            last = e;
            // Neither of these is about the size or the rate, and both tend to pass in seconds.
            if (const bool updating = e.statusCode() == Updating; again < (updating ? 6 : e.code() >= 502 && e.code() <= 504 ? 2 : 0)) {
                setPhase(Phase::Starting, updating ? u"Waiting for the game to finish updating"_s : u"Asking for a rig again"_s);
                extra = 600ms + 500ms * again++;
                at = (at + 1) % int(places.size());
                --i;
                last.reset();
            } else if (updating) {
                throw;
            } else if (at + 1 < places.size() && elsewhere(e.refusal(), e.statusCode())) {
                note(u"asking elsewhere"_s);
                ++at;
                --i;
                last.reset();
            } else if (!stepsDown(e.refusal())) {
                throw;
            } else if (plan::refusal(e.statusCode()) && i + 1 == modes.size() && ask.route == Route::Web) {
                // The last one. If the game is turned down with nothing on top as well, it is not about the settings.
                if (!ask.dlss.isDefault() || ask.saveSettings) {
                    note(u"without extras"_s);
                    ask.dlss = {};
                    ask.saveSettings = false;
                    --i;
                } else m_plainRefused = ask.mode.height <= plan::Everyone.height && ask.mode.fps <= plan::Everyone.fps;
            } else if (ask.hdr) {
                // The refusal does not say what it was about, and HDR is worth less than the size.
                note(u"without HDR"_s);
                m_noHdr = true;
                ask.hdr = false;
                --i;
            }
        }
        // A quick run of requests is itself turned down.
        co_await QCoro::sleepFor(400ms + extra);
    }
    throw last ? *last : SessionError(u"GeForce NOW couldn\u2019t start the game."_s);
}

// Plays what the queue asks for, and tells the service about it as it happens.
void Player::followAds(const std::shared_ptr<Cloudmatch>& cm, int run, const CloudSession& s)
{
    m_ads->onReport = [this, cm, run, s] { reportAds(cm, run, s); };
    m_ads->follow(s.ads);
    if (m_ads->unsent()) reportAds(cm, run, s);
}

QCoro::Task<void> Player::reportAds(std::shared_ptr<Cloudmatch> cm, int run, CloudSession s)
{
    if (m_adsBusy) co_return;
    m_adsBusy = true;
    while (run == m_run && m_ads->unsent()) {
        const auto updates = m_ads->take();
        bool sent = false;
        try {
            co_await cm->report(s, updates);
            sent = true;
        } catch (const ApiError& e) {
            if (run == m_run) note(u"ad not reported"_s, u"http %1"_s.arg(e.code()));
        } catch (const std::exception&) {
        }
        if (sent) continue;
        // In the order they happened, the next time the queue is asked.
        if (run == m_run) m_ads->giveBack(updates);
        break;
    }
    m_adsBusy = false;
}

QCoro::Task<CloudSession> Player::waitForSeat(std::shared_ptr<Cloudmatch> cm, int run, CloudSession s)
{
    int misses = 0, saidMs = 0;
    while (!s.ready()) {
        if (s.status < 1 || s.status > 3) throw SessionError(u"The session ended before it was ready."_s);
        if (s.ads.required && s.ads.browserOnly) {
            // Left in the queue it would never start, and it would block every other launch.
            m_session = {};
            endForSure(s.id, cm, {s.controlBase});
            throw SessionError(u"The ads in this queue only play in a web browser. Start the game at play.geforcenow.com, or try again here later."_s, SessionError::BrowserAds);
        }
        followAds(cm, run, s);
        const int q = s.queuePosition;
        if (s.setupMs != saidMs) note(u"setting up"_s, u"%1 ms to go, by the service"_s.arg(saidMs = s.setupMs));
        if (q > 0) setPhase(Phase::Queued, {}, q);
        else setPhase(Phase::Starting, u"Preparing your rig"_s, 0, s.setupMs);
        co_await QCoro::sleepFor(q > 10 ? 4000ms : 1500ms);
        if (run != m_run) throw Cancelled();
        try {
            s = co_await cm->poll(s);
            misses = 0;
        } catch (const SessionError& e) {
            if (e.statusCode() != 0 || ++misses > 20) throw;
        } catch (const ApiError&) {
            if (++misses > 20) throw;
        }
        if (run != m_run) throw Cancelled();
        m_session = s;
    }
    m_ads->stop();
    note(u"rig ready"_s, u"%1, %2"_s.arg(s.mode.valid() ? modeName(s.mode) : QString(), s.gpu));
    co_return s;
}

// Ten bits keep dark skies smooth, where eight fall into bands. Only the native route has them.
bool Player::wantsDeep(Mode m) const
{
    const QString codec = m_codecInstead.isEmpty() ? m_settings->codec() : m_codecInstead;
    return !m_safe && (codec == u"auto" || codec == u"hevc") && !m_settings->deepFailed() && hardware::decodesDeep(Codec::Hevc, {m.width, m.height});
}

// HDR takes ten bits, and a display that is showing it now.
bool Player::wantsHdr(Mode m) const { return m_settings->hdr() && m_displayHdr && hdrAllowed() && !m_noHdr && wantsDeep(m); }

LaunchRequest Player::claimRequest(const QString& appId, std::optional<Route> keep, std::optional<Mode> mode)
{
    Mode t = mode ? *mode : target();
    m_route = keep && !(*keep == Route::Native && m_noNative) ? *keep : (wantsNative(t) || wantsHdr(t)) && !m_noNative ? Route::Native : Route::Web;
    if (m_route == Route::Web && (t.height > 1440 || t.fps > 120)) t = {1920, 1080, 60};
    m_fresh = false;
    m_claimed = true;
    m_asked = t;
    LaunchRequest r;
    r.appId = appId;
    r.mode = t;
    r.route = m_route;
    r.reflex = m_reflex;
    r.finerHud = m_settings->hudSharpness() && finerHudAllowed();
    r.tenBit = m_route == Route::Native && wantsDeep(t);
    r.hdr = m_route == Route::Native && wantsHdr(t);
    r.audioChannels = m_route == Route::Native ? speakers() : 2;
    r.controllers = padBitmap(m_pads->connected());
    r.gamepad = m_pads->leading() && m_pads->connected();
    return r;
}

void Player::resume(const ActiveSession& a, const Game& g, std::optional<Mode> instead)
{
    if (!m_resumed || m_resumed->sessionId != a.sessionId) {
        m_reflex = m_settings->reflex();
        if (m_session.id != a.sessionId) m_place.clear();
    }
    m_resumed = a;
    m_pickedUp = true;
    if (!m_waysTried) m_way = m_settings->value("nativeWay").toInt() % EngineConfig::Ways;
    setPhase(Phase::Starting, a.status == 1 ? u"Waiting for your session"_s : u"Taking over your session"_s);
    begin(g, [this, a, instead](std::shared_ptr<Cloudmatch> cm, int run) -> QCoro::Task<CloudSession> {
        note(u"take over"_s);
        cm->onQueue = [this, run](int position) {
            if (run != m_run) return;
            if (position > 0) setPhase(Phase::Queued, {}, position);
            else setPhase(Phase::Starting, u"Waiting for your session"_s);
        };
        cm->onWait = [this, run, to = std::weak_ptr(cm)](const CloudSession& s) {
            if (const auto cm = to.lock(); cm && run == m_run && !s.ads.browserOnly) followAds(cm, run, s);
        };
        // One this computer started is claimed exactly as it was started. One from elsewhere keeps
        // the mode it runs at: a rig asked to come back at another can fail to. The safe retry asks
        // for 1080p at 60 fps, whatever it was started with.
        const auto known = m_safe ? std::nullopt : recall(a.sessionId);
        const auto ask = claimRequest(a.appId, known ? std::optional(known->first) : std::nullopt, known ? std::optional(known->second) : std::nullopt);
        const auto s = co_await cm->claim(placed(a), ask, !known && !m_safe, !m_noNative);
        if (run != m_run) throw Cancelled();
        if (const auto& got = cm->claimed()) {
            m_asked = got->mode;
            m_route = s.transport == Transport::Nvst ? Route::Native : Route::Web;
            const Mode want = chosen();
            if (instead) {
                if (*instead != m_asked) m_pending = u"%1 didn\u2019t start this time, so you\u2019re playing in %2"_s.arg(modeName(*instead), modeName(m_asked));
            } else if (!m_safe && (want.height != m_asked.height || want.fps != m_asked.fps)) m_pending = u"This game was started in %1 and stays that way until you start it again"_s.arg(modeName(m_asked));
        }
        note(u"rig ready"_s, modeName(m_asked));
        co_return s;
    });
}

// Connects again to the rig in hand. The game itself keeps going.
void Player::reconnect(const QString& step, std::optional<Mode> mode)
{
    const CloudSession s = m_session;
    const Variant* v = m_settings->variantFor(m_game);
    const QString appId = m_resumed ? m_resumed->appId : v ? v->id : m_game.id;
    const ActiveSession a{s.id, appId, s.status, s.controlBase, Cloudmatch::hostOf(s.controlBase)};
    m_resumed = a;
    const Route keep = m_route;
    setPhase(Phase::Starting, step);
    begin(m_game, [this, a, keep, mode](std::shared_ptr<Cloudmatch> cm, int) {
        // A change of mode picks its own way in. A plain retry goes back the way it came.
        return cm->claim(placed(a), claimRequest(a.appId, mode ? std::optional(keep) : std::nullopt, mode), false, true);
    });
}

// ---- The stream ----

// Where the rig is, by the service's name for it. Its rigs are taken to be alike in what they put up with.
QString Player::zone() const
{
    const QString by = Cloudmatch::hostOf(m_session.controlBase), asked = Cloudmatch::hostOf(m_place);
    return Cloudmatch::isZoneHost(by) ? by : asked.isEmpty() ? u"elsewhere"_s : asked;
}

// Left to Kumori, it is as many as the sound output has. One that was picked is asked for as it is,
// and mixed down here if it has to be.
int Player::speakers() const { return m_settings->audioChannels(m_settings->audioLayout() == u"auto" ? AudioOut::deviceChannels() : 8); }

void Player::connectTo(const CloudSession& s)
{
    setPhase(Phase::Connecting, u"Connecting to the rig"_s);
    // A claimed session can still list the mode it had before, so what was just asked for wins.
    Mode m = m_claimed || !s.modeFromServer ? m_asked : s.mode;
    if (!m.valid()) m = m_asked;
    m_asked = m;
    m_feed->reset();
    m_feed->setPace(m.fps, m_displayHz);
    m_feed->setFirst([this] { QMetaObject::invokeMethod(this, &Player::goLive, Qt::QueuedConnection); });
    EngineConfig c;
    c.session = s;
    c.mode = m;
    c.codec = m_safe ? u"h264"_s : m_codecInstead.isEmpty() ? m_settings->codec() : m_codecInstead;
    m_mbps = m_settings->bitrate();
    c.kbps = bitrateKbps(m, m_mbps);
    c.deep = m_deep = s.tenBit && s.transport == Transport::Nvst && wantsDeep(m);
    c.hdr = m_hdr = s.hdr && m_deep && wantsHdr(m);
    c.audioChannels = speakers();
    c.displayHz = m_displayHz;
    c.volume = loudness();
    c.feed = m_feed;
    c.way = m_way;
    c.tryWays = !m_safe && !m_waysTried && !m_settings->waysUseless(zone());
    note(u"connect"_s, u"%1, %2%3"_s.arg(modeName(m), s.transport == Transport::Nvst ? u"native"_s : u"web"_s, m_hdr ? u", in HDR"_s : wantsHdr(m) ? u", HDR not agreed to"_s : QString()));

    auto* e = m_engine = StreamEngine::make(c, this);
    connect(e, &StreamEngine::progress, this, [this](const QString& step) { if (m_phase == Phase::Connecting) setPhase(Phase::Connecting, step); });
    connect(e, &StreamEngine::rigAnswered, this, [this] {
        m_answered = true;
        note(u"rig answered"_s);
        if (m_phase == Phase::Connecting) m_watchdog.start(SignalingPolicy().firstPictureMs);
    });
    connect(e, &StreamEngine::inputReady, this, [this] { note(u"input ready"_s); });
    connect(e, &StreamEngine::waysUseless, this, [this] { m_settings->setWaysUseless(zone()); });
    connect(e, &StreamEngine::rumble, m_pads, &Pads::rumble);
    connect(e, &StreamEngine::timeWarning, this, &Player::sessionEnds);
    connect(e, &StreamEngine::told, this, &Player::heardFromRig);
    connect(e, &StreamEngine::stopped, this, [this, e](const QString& words, const QString& detail, Ending how) {
        if (e != m_engine) return;
        if (how == Ending::Taken) {
            taken(detail);
            return;
        }
        // A paused session is still there to go back to. One that is over before its first picture
        // never started.
        end(words, detail, how != Ending::Over || !m_liveSince.isValid(), how != Ending::Paused);
    });
    m_pads->setPointerSpeed(m_settings->mouseSpeed());
    m_pads->play(e->input(), true);
    m_lastPresented = 0;
    m_lastPresentedAt = 0;
    m_lastPackets = 0;
    m_packetsAt = m_heldAt = m_clock.elapsed() / 1000.0;
    m_unlisted = 0;
    m_ticker.start();
    // A session picked up from the list is already running: its rig answers fast or not at all.
    m_dlssState = {};
    m_dlssAsked = m_claimed ? QJsonObject() : dlssInPlan().json();
    if (!s.dlss.isEmpty()) qCInfo(playerLog).noquote() << "DLSS, by the service:" << QJsonDocument(s.dlss).toJson(QJsonDocument::Compact);
    m_watchdog.start(m_resumed && !m_everLive ? 40000 : SignalingPolicy().preOfferMs + 10000);
    emit linkChanged();
    e->start();
}

void Player::goLive()
{
    if (m_phase == Phase::Live || m_phase == Phase::Ended || !m_engine) return;
    m_watchdog.stop();
    m_fresh = false;
    m_everLive = true;
    if (m_pictureSince.isValid()) m_app->addPlayed(m_game, int(m_pictureSince.secsTo(QDateTime::currentDateTimeUtc()))); // up to a reconnect
    m_liveSince = m_pictureSince = QDateTime::currentDateTimeUtc();
    if (!m_playingSince.isValid()) m_playingSince = m_liveSince;
    if (!m_resumed && !m_sessionSince.isValid()) m_sessionSince = m_liveSince;
    m_worked = std::pair(m_route, m_asked);
    m_workedDeep = m_deep;
    m_workedHdr = m_hdr;
    // The next game starts the way that worked.
    if (m_route == Route::Native && m_settings->value("nativeWay").toInt() != m_way) m_settings->keep("nativeWay", m_way);
    m_waysTried = 0;
    m_health.reset();
    m_lowSaid = m_routeSaid = false;
    m_routeHealth.begin(m_clock.elapsed() / 1000.0);
    m_shortfallWords.clear();
    m_idle = IdleClock(m_settings->idleMinutes(), m_clock.elapsed() / 1000.0);
    note(u"playing"_s);
    m_pads->setPaused(m_menuOpen);
    setPhase(Phase::Live);
    // What there is to say about this launch comes before the hint.
    if (!m_pending.isEmpty()) emit notice(std::exchange(m_pending, {}));
    else sayHint();
    m_app->refreshMembership();
}

// Once ever: how to get to the menu.
void Player::sayHint()
{
    if (m_settings->value("menuHintShown").toBool()) return;
    m_settings->keep("menuHintShown", true);
    const QString keys = m_menuKeys ? m_menuKeys() : QString();
    if (m_pads->leading() && m_pads->connected()) emit notice(u"Hold Menu on your controller to open the Kumori menu"_s);
    else if (!keys.isEmpty()) emit notice(u"Press %1 to open the Kumori menu"_s.arg(keys));
}

// For the log: whether a native rig named its pointer.
void Player::checkPointer()
{
    if (m_pointerDone || m_route != Route::Native) return;
    const auto rig = m_engine->input();
    const bool seen = rig && rig->pointerSeen();
    if (!seen && m_liveSince.msecsTo(QDateTime::currentDateTimeUtc()) < 5000) return;
    m_pointerDone = true;
    note(u"pointer"_s, seen ? u"from the rig"_s : u"hidden"_s);
}

void Player::sessionEnds(int seconds)
{
    m_sessionEnds = QDateTime::currentDateTimeUtc().addSecs(seconds);
    const int mark = SessionEnd::mark(seconds);
    if (!mark || (m_endMark && mark >= m_endMark)) return;
    m_endMark = mark;
    const int mins = SessionEnd::minutes(seconds);
    emit notice(u"Your session ends in %1 %2"_s.arg(mins).arg(mins == 1 ? u"minute"_s : u"minutes"_s));
}

void Player::heardFromRig(const QJsonObject& message)
{
    const QString kind = message[u"messageType"_s].toString();
    const auto state = QJsonDocument::fromJson(message[u"data"_s].toString().toUtf8()).object();
    if (kind != u"DlssState" || state.isEmpty() || state == m_dlssState) return;
    m_dlssState = state;
    qCInfo(playerLog).noquote() << "DLSS, by the rig:" << QJsonDocument(state).toJson(QJsonDocument::Compact);
    emit statsChanged();
}

// Which game takes which of them is up to the service. It leaves out the rest without a word.
QVariantList Player::dlss() const
{
    QVariantList out;
    bool left = false;
    const auto add = [&](const QString& name, QLatin1StringView model, QLatin1StringView active) {
        if (!m_dlssAsked[model].toInt() && !m_session.dlss[model].toInt()) return;
        // In NVIDIA's numbers, where 2 is Preset A.
        const int n = m_session.dlss[model].toInt();
        if (!n) {
            left = true;
            return;
        }
        QString value = n == 1 ? u"Recommended"_s : u"Preset %1"_s.arg(QChar(u'A' + n - 2));
        // The rig only speaks up once the game uses DLSS.
        const int times = m_dlssState[u"fgCurrentMultiplier"_s].toInt();
        if (!m_dlssState.isEmpty()) value += !m_dlssState[active].toBool() ? u", off"_s : active == "fgOverrideActive"_L1 && times > 1 ? u", %1x"_s.arg(times) : u", on"_s;
        out << QVariantMap{{u"name"_s, name}, {u"value"_s, value}};
    };
    add(u"Super Resolution"_s, "srModel"_L1, "srOverrideActive"_L1);
    add(u"Ray Reconstruction"_s, "rrModel"_L1, "rrOverrideActive"_L1);
    add(u"Frame Generation"_s, "fgModel"_L1, "fgOverrideActive"_L1);
    if (out.isEmpty() && left) out << QVariantMap{{u"name"_s, u"DLSS"_s}, {u"value"_s, u"Not available"_s}};
    return out;
}

void Player::touched()
{
    m_touchedAt = m_clock.elapsed() / 1000.0;
    m_idle.touched(m_touchedAt);
    if (m_idleLeft >= 0) {
        m_idleLeft = -1;
        emit idleChanged();
    }
}

void Player::tick()
{
    if (!m_engine) return;
    const double now = m_clock.elapsed() / 1000.0;
    StreamStats s = m_engine->stats();
    s.targetFps = m_asked.fps;
    s.refreshHz = m_displayHz;
    s.framesShown = m_feed->presented();
    s.framesDropped = m_feed->dropped();
    s.ageMs = m_feed->ageMs();
    if (const double longest = m_feed->pace().first.longest(); longest > 0) s.longestMs = longest;
    if (m_lastPresentedAt > 0 && now > m_lastPresentedAt) s.shownFps = std::max<qint64>(0, s.framesShown - m_lastPresented) / (now - m_lastPresentedAt);
    m_lastPresented = s.framesShown;
    m_lastPresentedAt = now;
    const bool seen = m_feed->seen();
    if (!seen) s.shownFps = -1; // nothing is drawn while the window is covered
    s.fps = s.shownFps >= 0 ? s.shownFps : s.decodedFps;
    m_stats = s;
    emit statsChanged();
    // For telling afterwards what a stream was like. Figures only.
    if (m_phase == Phase::Live && ++m_ticks % 15 == 0)
        qCInfo(playerLog).noquote() << u"shown %1 decoded %2 dropped %3 lost %4 latency %5 jitter %6 mbps %7%8"_s.arg(s.shownFps, 0, 'f', 1).arg(s.decodedFps, 0, 'f', 1).arg(s.framesDropped).arg(s.packetsLost).arg(s.rttMs, 0, 'f', 0).arg(s.jitterMs, 0, 'f', 1).arg(s.mbps, 0, 'f', 1).arg(seen ? QString() : u" | window not in view"_s);
    if (m_phase != Phase::Live) {
        // Someone who is in another window meanwhile has not lost the game: it plays all the same.
        if (m_phase == Phase::Connecting && s.framesDecoded > 0 && !seen) {
            note(u"covered"_s);
            goLive();
            return;
        }
        // Packets that never become pictures: this machine cannot play the codec the rig picked.
        if (s.packetsReceived > 900 && s.framesDecoded == 0 && m_codecInstead.isEmpty() && s.codec == u"AV1" && m_session.ready()) {
            m_codecInstead = u"hevc"_s;
            reconnect(u"Switching to HEVC"_s, m_asked);
        }
        return;
    }
    // Nobody plays a game that is not there to be seen, so nothing below counts meanwhile.
    if (quiet(s, now)) return;
    judge(now);
    if (m_ticks % 15 == 0) {
        const auto [came, drawn] = m_feed->evenness();
        qCInfo(playerLog).noquote() << u"evenness: came late %1, longest %2 ms | drawn late %3, longest %4 ms | display %5 Hz"_s.arg(came.late).arg(came.longestMs, 0, 'f', 1).arg(drawn.late).arg(drawn.longestMs, 0, 'f', 1).arg(m_displayHz, 0, 'f', 2);
        // The middle one and what one in twenty exceeds.
        const auto [waits, ages] = m_feed->waits();
        qCInfo(playerLog).noquote() << u"here: decoding %1 ms | decoded to drawn %2, %3 ms | first packet to drawn %4, %5 ms"_s.arg(s.decodeMs, 0, 'f', 1).arg(waits.middle, 0, 'f', 1).arg(waits.high, 0, 'f', 1).arg(ages.middle, 0, 'f', 1).arg(ages.high, 0, 'f', 1);
    }
    checkPointer();

    if (m_input && m_input->lastActivityMs() > m_inputSeen) {
        m_inputSeen = m_input->lastActivityMs();
        touched();
    }
    if (judgeRoute(now)) return;
    if (m_idle.expired(now)) {
        const int minutes = m_idle.minutes();
        note(u"idle"_s);
        const auto session = m_session;
        const auto resumed = m_resumed;
        QStringList bases{session.controlBase};
        if (resumed) bases += Cloudmatch::endBases(*resumed);
        bases << m_app->places();
        if (m_pictureSince.isValid()) m_app->addPlayed(m_game, int(m_pictureSince.secsTo(QDateTime::currentDateTimeUtc())));
        m_pictureSince = {};
        ++m_run;
        stopEngine();
        m_session = {};
        m_resumed.reset();
        endForSure(session.id, newCloud(), bases);
        setMenuOpen(false);
        setPhase(Phase::Ended, u"No input for %1"_s.arg(minutes == 60 ? u"1 hour"_s : u"%1 minutes"_s.arg(minutes)));
        return;
    }
    const double left = m_idle.warning(now) ? m_idle.left(now) : -1;
    if (left != m_idleLeft) {
        m_idleLeft = left;
        emit idleChanged();
    }
    // The membership's time: said once at an hour left and again at a quarter of one.
    if (const auto time = m_app->secondsLeft(m_liveSince); time && std::isfinite(*time)) {
        for (const int mark : {60, 15}) {
            if (*time > mark * 60 || m_warned.contains(mark)) continue;
            for (const int m : {60, 15}) if (*time <= m * 60) m_warned.insert(m);
            if (*time > 0) emit notice(u"%1 of playtime left this month"_s.arg(playtime::label(*time)));
            break;
        }
    }
    if (s.height > 0 && ++m_sizeChecks == 3 && s.height < m_asked.height - m_asked.height / 10)
        emit notice(u"GeForce NOW is sending %1 for this game, not %2"_s.arg(linesName(s.height), linesName(m_asked.height)));
}

bool Player::quiet(const StreamStats& s, double now)
{
    if (s.packetsReceived != m_lastPackets) {
        m_lastPackets = s.packetsReceived;
        m_packetsAt = now;
        if (!m_engine->letGo()) m_heldAt = now;
        m_unlisted = 0;
        return false;
    }
    if (now - m_packetsAt < 2) return false;
    m_health.reset();
    if (!m_asking) askWhoPlays();
    return true;
}

// The rig need not say that another device has taken the game: the pictures simply stop. The
// server knows. When it can be reached from here and has the game running, this device's
// connection is fine and the pictures are going somewhere else.
QCoro::Task<void> Player::askWhoPlays()
{
    m_asking = true;
    const QPointer self(this);
    const int run = m_run;
    const QString id = m_session.id;
    const auto packets = m_lastPackets;
    const auto status = co_await m_app->askAbout(id);
    if (!self) co_return;
    if (run == m_run && m_engine && m_phase == Phase::Live && m_engine->packetsReceived() == packets) {
        const double silent = m_clock.elapsed() / 1000.0 - m_packetsAt;
        // One that hung up long before the pictures stopped says nothing about why they did.
        const bool letGo = m_engine->letGo() && m_packetsAt - m_heldAt < 3;
        if (silent >= 2) {
            note(u"quiet"_s, u"%1 s, the session is %2, the rig has %3"_s.arg(silent, 0, 'f', 1).arg(status ? QString::number(*status) : u"unknown"_s, letGo ? u"hung up"_s : u"not hung up"_s));
            const bool paused = status && *status >= 4 && *status <= 6;
            if (status && *status >= 1 && *status <= 3) {
                m_unlisted = 0;
                // The way for the pictures alone can fail for some seconds too, and comes back.
                if (letGo || silent >= 12) taken(u"the session runs on without us"_s);
            } else if (status && ++m_unlisted >= 2) {
                if (paused) end(u"The rig paused the stream. Your game is still open, so try again to go back to it."_s, u"listed as paused"_s, true, false);
                else end(u"The rig ended the stream."_s, u"no longer listed"_s, false);
            }
        }
    }
    co_await QCoro::sleepFor(1500ms);
    if (self) m_asking = false;
}

// The game is the other device's now. It is left alone until the player asks for it back, or the
// two would take it from each other in turn.
void Player::taken(const QString& detail)
{
    if (m_phase == Phase::None || m_phase == Phase::Ended) return;
    note(u"taken over"_s, detail);
    if (m_pictureSince.isValid()) m_app->addPlayed(m_game, int(m_pictureSince.secsTo(QDateTime::currentDateTimeUtc())));
    m_pictureSince = {};
    ++m_run;
    if (m_engine) m_engine->handOver();
    stopEngine();
    setMenuOpen(false);
    m_failed = m_takenOver = true;
    m_phase = Phase::Ended;
    m_message = u"The session was taken over by another device."_s;
    emit phaseChanged();
    m_app->refreshSessions();
}

void Player::judge(double now)
{
    // Signing in and loading run at any rate, and the first seconds are uneven on every stream.
    const auto time = QDateTime::currentDateTimeUtc();
    const bool settled = m_pictureSince.isValid() && m_pictureSince.secsTo(time) > 4 && m_playingSince.secsTo(time) >= FrameHealth::Quiet && !m_menuOpen && m_feed->seen();
    if (!settled) m_health.reset();
    const auto why = settled ? m_health.update(now, m_stats.targetFps, m_stats.shownFps, m_stats.decodedFps, m_stats.refreshHz, m_route == Route::Native && m_stats.lossPct < 1) : Shortfall::None;
    const QString words = FrameHealth::words(why, m_stats.targetFps, m_stats.shownFps, m_stats.decodedFps, m_stats.refreshHz);
    if (words != m_shortfallWords) {
        m_shortfallWords = words;
        emit shortfallChanged();
    }
    if (why != Shortfall::None && !m_lowSaid && m_settings->stats() == u"off" && now - m_health.since().value_or(now) >= 10) {
        m_lowSaid = true;
        emit notice(words);
    }
}

// Takes another way by itself when this one keeps losing packets and nobody would notice, and
// otherwise says once where to do it.
bool Player::judgeRoute(double now)
{
    if (m_route != Route::Native || !m_session.ready() || !m_routeHealth.update(now, m_stats.framesWaited)) return false;
    if (!m_menuOpen && m_routeHealth.free(now, m_touchedAt, m_away)) {
        m_routeHealth.taken(now);
        note(u"new route"_s, m_away ? u"while away"_s : u"before playing"_s);
        renew();
        return true;
    }
    if (m_playingSince.secsTo(QDateTime::currentDateTimeUtc()) >= RouteHealth::Quiet && !std::exchange(m_routeSaid, true)) {
        note(u"losing packets"_s);
        emit notice(u"High packet loss. Try Reconnect in the menu"_s);
    }
    return false;
}

QString Player::modeText() const
{
    const Mode m{m_stats.width > 0 ? m_stats.width : m_asked.width, m_stats.height > 0 ? m_stats.height : m_asked.height, m_asked.fps};
    return m.valid() ? modeName(m) : QString();
}

QString Player::timeLeft() const
{
    const auto s = m_app->secondsLeft(m_liveSince);
    return !s ? QString() : std::isinf(*s) ? u"Unlimited"_s : playtime::label(*s);
}

bool Player::timeLow() const
{
    const auto s = m_app->secondsLeft(m_liveSince);
    return s && *s < 3600;
}

QString Player::playedFor() const { return m_liveSince.isValid() ? playtime::label(double(m_playingSince.secsTo(QDateTime::currentDateTimeUtc()))) : QString(); }

// The longest one session may last: what NVIDIA's membership page gives for each plan.
static double longestSession(const QString& tier) { return 3600.0 * (tier == u"Ultimate" ? 8 : tier == u"Performance" || tier == u"Founders" ? 6 : tier == u"Free" ? 1 : 0); }

std::optional<double> Player::sessionSeconds() const
{
    if (!m_liveSince.isValid()) return std::nullopt;
    const auto now = QDateTime::currentDateTimeUtc();
    if (m_sessionEnds.isValid()) return std::max(0.0, double(now.secsTo(m_sessionEnds)));
    const double most = longestSession(m_app->tier());
    if (!most || !m_sessionSince.isValid()) return std::nullopt;
    return std::max(0.0, most - double(m_sessionSince.secsTo(now)));
}

QString Player::sessionLeft() const
{
    const auto s = sessionSeconds();
    return s ? playtime::label(*s) : QString();
}

double Player::sessionUsed() const
{
    const auto s = sessionSeconds();
    const double most = longestSession(m_app->tier());
    return s && most ? std::clamp(1 - *s / most, 0.0, 1.0) : 0;
}

bool Player::sessionLow() const
{
    const auto s = sessionSeconds();
    return s && *s < 1800;
}

void Player::setMenuOpen(bool open)
{
    if (open && m_phase != Phase::Live) return;
    if (open == m_menuOpen) return;
    m_menuOpen = open;
    m_pads->setPaused(open || m_phase != Phase::Live);
    touched();
    emit menuChanged();
}

void Player::setMuted(bool on)
{
    if (on == m_muted) return;
    m_muted = on;
    setLoudness();
    emit mutedChanged();
}

void Player::setAway(bool on)
{
    if (std::exchange(m_away, on) == on) return;
    m_feed->setAway(on);
    setLoudness();
}

float Player::loudness() const { return m_muted || (m_away && m_settings->muteAway()) ? 0.f : float(m_settings->volume()) / 100.f; }

void Player::setLoudness()
{
    if (m_engine) m_engine->setVolume(loudness());
}

void Player::refreshPicture()
{
    if (m_engine) m_engine->requestKeyframe();
}

void Player::renew()
{
    if (!m_session.ready() || m_phase != Phase::Live) return;
    setMenuOpen(false);
    m_pending.clear();
    reconnect(u"Reconnecting"_s, m_asked);
}

void Player::changeStream(int lines, int fps, int mbps)
{
    // The picture stays, so what was chosen for it does too: it may not be what the display made of it.
    if (QSize(lines, fps) == asked()) {
        m_settings->setBitrate(mbps);
        if (mbps == m_mbps) return;
        setMenuOpen(false);
        if (!m_session.ready() || (m_phase != Phase::Live && m_phase != Phase::Connecting)) return;
        m_pending.clear();
        reconnect(u"Changing the bitrate"_s, m_asked);
        return;
    }
    const bool same = lines == m_settings->lines() && fps == m_settings->fps();
    m_settings->setBitrate(mbps);
    m_settings->setLines(lines);
    m_settings->setFps(fps);
    const Mode want = chosen();
    const bool samePicture = m_asked.height == want.height && m_asked.fps == want.fps;
    if (same && samePicture && mbps == m_mbps) return;
    setMenuOpen(false);
    if (!m_session.ready() || (m_phase != Phase::Live && m_phase != Phase::Connecting)) return;
    m_pending.clear();
    if (samePicture) {
        // The same rig, the same way in and the same picture, with more or less room for it.
        reconnect(u"Changing the bitrate"_s, m_asked);
        return;
    }
    // A rig that was given to the browser client goes no higher, so say what will.
    if (m_route == Route::Web && m_noNative && wantsNative(want)) {
        const QString note = u"To play in %1, end this game and start it again"_s.arg(modeName(want));
        if (m_asked.height == 1080 && m_asked.fps == 60) {
            emit notice(note);
            return;
        }
        m_pending = note;
    }
    // A mode picked by hand ends the safe retry, which only ever asks for 1080p at 60 fps.
    m_safe = false;
    reconnect(u"Switching to %1"_s.arg(modeName(want)), std::nullopt);
}

// ---- Going wrong ----

bool Player::offersSafeMode() const
{
    if (m_safe || !m_game.valid() || m_liveSince.isValid() || m_notEntitled) return false; // it was tried
    return m_settings->lines() != 1080 || m_settings->fps() != 60 || m_settings->codec() != u"h264";
}

void Player::retrySafe()
{
    if (m_phase != Phase::Ended) return;
    m_safe = true;
    m_pending.clear();
    note(u"safe mode"_s);
    if (m_session.ready()) reconnect(u"Trying 1080p at 60 fps"_s, Mode{1920, 1080, 60});
    else if (m_resumed) resume(*m_resumed, m_game);
    else start(m_game);
}

void Player::retry()
{
    if (m_phase != Phase::Ended) return;
    note(u"try again"_s);
    m_pending.clear();
    if (m_session.ready()) reconnect(u"Reconnecting"_s, m_asked.valid() ? std::optional(m_asked) : std::nullopt);
    else if (m_resumed) resume(*m_resumed, m_game);
    else if (m_game.valid()) start(m_game);
    else finish();
}

void Player::afterPause(int ms, std::function<void()> then)
{
    const int run = ++m_run;
    QTimer::singleShot(ms, this, [this, run, then = std::move(then)] { if (run == m_run) then(); });
}

// A native stream that failed before its picture is tried once at 1440p, then as the browser
// client.
bool Player::fallBack(const QString& detail)
{
    if (m_route != Route::Native || !m_game.valid() || m_shutting) return false;
    // The rig may have minded being asked by several ways, so it is gone back to without that.
    if (m_engine && m_engine->onTrial() && m_session.ready()) {
        note(u"several ways failed"_s, detail);
        m_settings->setWaysUseless(zone());
        setMenuOpen(false);
        reconnect(u"Trying another way"_s, m_asked);
        return true;
    }
    if (m_liveSince.isValid() || (!m_resumed && !m_fresh)) return false;
    // The least to give up is HDR.
    if (m_hdr && m_answered && m_session.ready() && (!m_worked || !m_workedHdr)) {
        note(u"HDR failed"_s, detail);
        m_noHdr = true;
        reconnect(u"Trying another way"_s, m_asked);
        return true;
    }
    // Try the new mode with eight bits before giving up on its size or rate.
    if (m_deep && m_answered && m_session.ready() && (!m_worked || !m_workedDeep)) {
        note(u"native failed"_s, detail);
        m_settings->setDeepFailed();
        reconnect(u"Trying another way"_s, m_asked);
        return true;
    }
    // Going back to a rig that has streamed this way before. After a drop the network is the likely
    // cause, and 1080p would be a worse picture for nothing. After a change of mode, the one that
    // did play is the one to go back to.
    if (m_worked && m_worked->first == m_route) {
        const Mode back = m_worked->second;
        if (!m_session.ready() || m_asked == back) return false;
        note(u"mode failed"_s, detail);
        const QString words = u"%1 didn\u2019t start, so you\u2019re back in %2"_s.arg(modeName(m_asked), modeName(back));
        reconnect(u"Going back to %1"_s.arg(modeName(back)), back);
        m_pending = words;
        return true;
    }
    note(u"native failed"_s, detail);
    const auto session = m_session;
    const Game g = m_game;
    // The rig is still there, so it is asked again, another way, before a new one is. Without a
    // picture at one size there is none at another either.
    const bool silent = m_answered || m_waysTried > 0;
    if (silent && session.ready() && m_waysTried + 1 < EngineConfig::Ways) {
        ++m_waysTried;
        m_way = (m_way + 1) % EngineConfig::Ways;
        stopEngine();
        reconnect(u"Trying another way"_s, m_asked);
        return true;
    }
    if (silent) m_settings->setNativeFailed(NativeRoute);
    if (m_pickedUp && m_resumed) {
        const auto a = *m_resumed;
        const Mode tried = m_asked;
        m_noNative = true;
        stopEngine();
        afterPause(200, [this, a, g, tried] { resume(a, g, tried); });
        return true;
    }
    if (!silent && m_asked.height > 1440 && !m_nativeCeiling) m_nativeCeiling = 1440;
    else m_noNative = true;
    stopEngine();
    m_session = {};
    m_fresh = false;
    setPhase(Phase::Starting, m_noNative ? u"Trying another way"_s : u"Trying 1440p"_s);
    if (session.valid()) endForSure(session.id, newCloud(), {session.controlBase});
    afterPause(1500, [this, g] { start(g); });
    return true;
}

// A session picked up from the list that never answered cannot be streamed. Waiting for it again
// only hangs again, so it is ended and the game started fresh, once.
bool Player::restartSilent()
{
    if (!m_resumed || m_everLive || m_restarted || m_answered || !m_session.valid() || !m_game.valid()) return false;
    m_restarted = true;
    note(u"silent session"_s);
    const auto session = m_session;
    const Game g = m_game;
    stopEngine();
    m_session = {};
    m_resumed.reset();
    setPhase(Phase::Starting, u"Starting the game again"_s);
    endForSure(session.id, newCloud(), {session.controlBase});
    afterPause(2000, [this, g] {
        start(g);
        m_pending = u"The running session didn\u2019t answer, so Kumori ended it and started the game again"_s;
    });
    return true;
}

void Player::end(const QString& words, const QString& detail, bool failed, bool another)
{
    if (m_phase == Phase::None || m_phase == Phase::Ended) return;
    if (failed && another && (fallBack(detail) || restartSilent())) return;
    note(failed ? u"failed"_s : u"over"_s, detail);
    if (m_pictureSince.isValid()) m_app->addPlayed(m_game, int(m_pictureSince.secsTo(QDateTime::currentDateTimeUtc())));
    m_pictureSince = {};
    // A rig asked for just now that never answered will not answer later. Give it back, so it uses
    // up no play time and Try Again asks for another.
    if (failed && !m_resumed && !m_claimed && !m_answered && m_session.valid()) {
        endForSure(m_session.id, newCloud(), QStringList{m_session.controlBase} + m_app->places());
        m_session = {};
    }
    // The game itself is over, so there is nothing left to hold on to.
    if (!failed) {
        m_session = {};
        m_resumed.reset();
    }
    ++m_run;
    stopEngine();
    setMenuOpen(false);
    m_failed = failed;
    m_phase = Phase::Ended;
    m_message = words;
    emit phaseChanged();
    m_app->refreshSessions();
}

// ---- Leaving ----

void Player::stopEngine()
{
    m_watchdog.stop();
    m_ticker.stop();
    if (m_idleLeft >= 0) {
        m_idleLeft = -1;
        emit idleChanged();
    }
    if (!m_shortfallWords.isEmpty()) {
        m_shortfallWords.clear();
        emit shortfallChanged();
    }
    m_pads->stop();
    if (!m_engine) return;
    auto* e = std::exchange(m_engine, nullptr);
    disconnect(e, nullptr, this, nullptr);
    disconnect(e, nullptr, m_pads, nullptr);
    emit linkChanged();
    m_feed->setFirst(nullptr);
    m_closing = e->close();
    m_closedAt.invalidate();
    m_closing.then(this, [this, e] {
        m_closedAt.start();
        e->deleteLater();
        checkSettled();
    });
}

void Player::cancel()
{
    if (m_phase == Phase::Live || m_phase == Phase::None) return;
    note(u"cancelled"_s);
    // A game that was already running is left running. Only a rig asked for just now is given back.
    if (m_resumed) leave();
    else quit();
}

void Player::leave()
{
    if (m_phase == Phase::None) return;
    note(u"left"_s);
    ++m_run;
    if (m_cloud) m_cloud->cancel();
    stopEngine();
    finish();
    m_app->refreshSessions();
}

void Player::quit()
{
    if (m_phase == Phase::None) return;
    note(u"ended"_s);
    const auto session = m_session;
    const auto resumed = m_resumed;
    const Game g = m_game;
    const bool requesting = !resumed && !session.ready() && (m_phase == Phase::Starting || m_phase == Phase::Queued);
    auto known = m_known;
    ++m_run;
    if (m_cloud) m_cloud->cancel();
    stopEngine();
    finish();
    if (session.valid()) {
        QStringList bases{session.controlBase};
        if (resumed) bases += Cloudmatch::endBases(*resumed);
        bases << m_app->places();
        known.insert(session.id);
        endForSure(session.id, newCloud(), bases);
    } else if (resumed) {
        endForSure(resumed->sessionId, newCloud(), Cloudmatch::endBases(*resumed));
    } else {
        m_app->refreshSessions();
    }
    // The request may have reached the server although its answer was not waited for.
    if (requesting && g.valid()) sweep(g, known);
}

void Player::quitRunning(const Game& g)
{
    if (const auto a = m_app->sessionFor(g)) endForSure(a->sessionId, newCloud(), Cloudmatch::endBases(*a));
}

void Player::dismiss() { if (m_phase == Phase::Ended) finish(); }

// Ends a session for `g` that turned up after its launch was called off. Not once the same game was
// started again, as that launch may have picked it up.
QCoro::Task<void> Player::sweep(Game g, QSet<QString> known)
{
    const auto started = [&] { return m_phase != Phase::None && m_game == g; };
    for (const auto wait : {3s, 8s}) {
        co_await QCoro::sleepFor(wait);
        if (started()) co_return;
        co_await m_app->refreshSessions();
        if (started()) co_return;
        for (const auto& a : m_app->sessions())
            if (g.matches(a.appId) && !known.contains(a.sessionId)) endForSure(a.sessionId, newCloud(), Cloudmatch::endBases(a));
    }
}

void Player::endForSure(QString id, std::shared_ptr<Cloudmatch> cm, QStringList bases)
{
    if (id.isEmpty()) return;
    bases.removeDuplicates();
    m_app->hideWhileEnding(id);
    endLoop(id, cm, bases);
}

// Asks the server to end a session, checks that it is gone, and asks again where it still lists it.
QCoro::Task<void> Player::endLoop(QString id, std::shared_ptr<Cloudmatch> cm, QStringList first)
{
    ++m_ending;
    QStringList bases = first;
    bool accepted = false;
    for (int round = 0; round < 3; ++round) {
        try {
            if (co_await cm->end(id, bases)) accepted = true;
        } catch (const std::exception&) {
        }
        // The window is closed and the server has said yes: nothing more to wait for.
        if (m_shutting && accepted) break;
        co_await QCoro::sleepFor(round == 0 ? 1000ms : 2500ms);
        co_await m_app->refreshSessions();
        const auto still = m_app->listed(id);
        if (!still) break;
        bases = Cloudmatch::endBases(*still) + first;
        bases.removeDuplicates();
    }
    --m_ending;
    const auto left = m_app->listed(id);
    if (accepted && left && (left->status < 1 || left->status > 3)) m_app->windingDown(id);
    else m_app->doneEnding(id);
    checkSettled();
}

void Player::finish()
{
    if (m_pictureSince.isValid()) m_app->addPlayed(m_game, int(m_pictureSince.secsTo(QDateTime::currentDateTimeUtc())));
    // NVIDIA takes a moment to book the time just played.
    if (m_everLive) {
        QTimer::singleShot(5000, m_app, [app = m_app] {
            app->refreshMembership();
            app->refreshLibrary();
        });
    }
    setMenuOpen(false);
    m_session = {};
    m_resumed.reset();
    m_route = Route::Web;
    m_asked = {};
    m_fresh = m_claimed = m_safe = m_notEntitled = m_plainRefused = m_noNative = m_noHdr = m_pickedUp = m_everLive = m_answered = m_restarted = false;
    m_nativeCeiling = m_waysTried = 0;
    m_pointerDone = false;
    m_codecInstead.clear();
    m_pending.clear();
    m_warned.clear();
    m_liveSince = m_pictureSince = m_playingSince = m_sessionSince = m_sessionEnds = {};
    m_worked.reset();
    m_endMark = 0;
    // Muting is for the game on screen. The next one starts with its sound on.
    setMuted(false);
    m_stats = {};
    m_feed->reset();
    setPhase(Phase::None);
    emit statsChanged();
}

void Player::shutDown()
{
    m_shutting = true;
    if (m_phase == Phase::Ended) finish();
    else if (m_phase == Phase::Live) leave(); // only End Game ends a game
    else if (m_phase != Phase::None) cancel();
    // Never holds the window's process open for long, whatever the network does.
    QTimer::singleShot(8000, this, &Player::quitReady);
    checkSettled();
}

void Player::checkSettled()
{
    if (m_shutting && m_ending == 0 && (!m_closing.isValid() || m_closing.isFinished())) emit quitReady();
}

void Player::showFixture(Phase phase, const QString& message, int queue, const Game& g, const StreamStats& s, bool failed, bool takenOver)
{
    m_game = g;
    m_stats = s;
    m_session.gpu = phase == Phase::Live ? u"4080h / L40S"_s : QString();
    m_session.dlss = phase == Phase::Live ? QJsonObject{{u"srModel"_s, 12}, {u"rrModel"_s, 5}, {u"fgModel"_s, 3}} : QJsonObject();
    m_dlssState = phase == Phase::Live ? QJsonObject{{u"srOverrideActive"_s, true}, {u"rrOverrideActive"_s, false}, {u"fgOverrideActive"_s, true}, {u"fgCurrentMultiplier"_s, 4}} : QJsonObject();
    m_place = m_app->place();
    m_asked = {s.width, s.height, s.targetFps};
    m_phase = phase;
    m_message = message;
    m_queue = queue;
    m_setupMs = phase == Phase::Starting ? 20000 : -1;
    m_failed = failed;
    m_takenOver = takenOver;
    if (phase == Phase::Live) m_liveSince = m_playingSince = m_sessionSince = QDateTime::currentDateTimeUtc().addSecs(-3900);
    emit gameChanged();
    emit phaseChanged();
    emit statsChanged();
}

void Player::showFixtureWarning(double idleLeft, const QString& shortfall)
{
    m_idleLeft = idleLeft;
    m_shortfallWords = shortfall;
    emit idleChanged();
    emit shortfallChanged();
}

} // namespace kumori
