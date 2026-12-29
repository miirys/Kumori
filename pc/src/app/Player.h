#pragma once

#include "app/AdBreak.h"
#include "app/AppModel.h"
#include "app/StreamHealth.h"
#include "pads/Pads.h"
#include "input/StreamInput.h"
#include "stream/Engine.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QSize>
#include <QTimer>

namespace kumori {

class Cloudmatch;
class PictureFeed;

// Starts a game, follows it through the queue, runs the stream and ends it.
class Player : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("One per app")

    Q_PROPERTY(Phase phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(bool active READ active NOTIFY phaseChanged)
    Q_PROPERTY(QString message READ message NOTIFY phaseChanged)
    Q_PROPERTY(int queue READ queue NOTIFY phaseChanged)
    Q_PROPERTY(int setupMs READ setupMs NOTIFY phaseChanged)
    Q_PROPERTY(kumori::AdBreak* ads READ ads CONSTANT) // the ads in a free plan's queue
    Q_PROPERTY(bool failed READ failed NOTIFY phaseChanged)
    Q_PROPERTY(bool holdsSession READ holdsSession NOTIFY phaseChanged)
    Q_PROPERTY(bool takenOver READ takenOver NOTIFY phaseChanged)
    Q_PROPERTY(bool offersSafeMode READ offersSafeMode NOTIFY phaseChanged)
    // It ended because the account has no membership, not even the free one, which NVIDIA's website has.
    Q_PROPERTY(bool needsMembership READ needsMembership NOTIFY phaseChanged)
    // What the plan makes of the picture in Settings: "1080p at 60 fps", or nothing when it has it.
    Q_PROPERTY(QString heldTo READ heldTo NOTIFY planChanged)
    Q_PROPERTY(bool resuming READ resuming NOTIFY phaseChanged)
    Q_PROPERTY(kumori::Game game READ game NOTIFY gameChanged)
    Q_PROPERTY(kumori::StreamStats stats READ stats NOTIFY statsChanged)
    Q_PROPERTY(QString modeText READ modeText NOTIFY statsChanged)
    Q_PROPERTY(QString rig READ rig NOTIFY statsChanged)
    Q_PROPERTY(QString region READ region NOTIFY statsChanged) // where that is, if it was asked for from here
    Q_PROPERTY(QString shortfall READ shortfall NOTIFY shortfallChanged)
    Q_PROPERTY(double idleLeft READ idleLeft NOTIFY idleChanged)
    // Seconds without input before the session ends, or -1 with the timer off.
    Q_PROPERTY(double idleIn READ idleIn NOTIFY statsChanged)
    Q_PROPERTY(bool timeLow READ timeLow NOTIFY statsChanged)
    Q_PROPERTY(QSize asked READ asked NOTIFY statsChanged) // lines and frame rate of the stream on now
    Q_PROPERTY(int bitrate READ bitrate NOTIFY statsChanged) // what the stream on now was asked to stay under, in Mbps; 0 is automatic
    Q_PROPERTY(bool reflex READ reflex NOTIFY statsChanged) // as the game on now was started
    // Each DLSS setting the game on now was started with, and what the rig says has come of it.
    Q_PROPERTY(QVariantList dlss READ dlss NOTIFY statsChanged)
    Q_PROPERTY(bool hdr READ hdr NOTIFY linkChanged) // agreed for the stream on now
    Q_PROPERTY(QString timeLeft READ timeLeft NOTIFY statsChanged)
    Q_PROPERTY(QString playedFor READ playedFor NOTIFY statsChanged)
    // This session's time: what is left of it as words, and how much is used, from 0 to 1. Nothing
    // while neither the rig nor the plan has said.
    Q_PROPERTY(QString sessionLeft READ sessionLeft NOTIFY statsChanged)
    Q_PROPERTY(double sessionUsed READ sessionUsed NOTIFY statsChanged)
    Q_PROPERTY(bool sessionLow READ sessionLow NOTIFY statsChanged)
    Q_PROPERTY(bool menuOpen READ menuOpen WRITE setMenuOpen NOTIFY menuChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(QStringList trace READ trace NOTIFY phaseChanged)

public:
    enum class Phase { None, Starting, Queued, Connecting, Live, Ended };
    Q_ENUM(Phase)

    Player(AppModel* app, Settings* settings, Pads* pads, QObject* parent = nullptr);
    ~Player() override;

    Phase phase() const { return m_phase; }
    bool active() const { return m_phase != Phase::None; }
    QString message() const { return m_message; }
    int queue() const { return m_queue; }
    // How long the service says a rig takes to set up: 0 when it does not say, and -1 while no rig is.
    int setupMs() const { return m_setupMs; }
    AdBreak* ads() const { return m_ads; }
    bool failed() const { return m_failed; }
    bool holdsSession() const { return m_session.valid() || m_resumed; }
    // Another device has the game that was on here.
    bool takenOver() const { return m_takenOver; }
    bool needsMembership() const { return m_phase == Phase::Ended && m_failed && m_notEntitled && m_app->plan() == plan::State::None; }
    QString heldTo() const;
    bool resuming() const { return m_resumed.has_value(); }
    bool offersSafeMode() const;
    Game game() const { return m_game; }
    StreamStats stats() const { return m_stats; }
    QString modeText() const;
    QString rig() const;
    QString region() const;
    QString zone() const;
    QString shortfall() const { return m_shortfallWords; }
    double idleLeft() const { return m_idleLeft; }
    double idleIn() const { return m_idle.on() ? m_idle.left(m_clock.elapsed() / 1000.0) : -1; }
    bool timeLow() const;
    int bitrate() const { return m_mbps; }
    bool reflex() const { return m_reflex; }
    QVariantList dlss() const;
    bool hdr() const { return m_hdr; }
    QSize asked() const { return {m_asked.height, m_asked.fps}; }
    QString timeLeft() const;
    QString playedFor() const;
    QString sessionLeft() const;
    double sessionUsed() const;
    bool sessionLow() const;
    // Since the game's first picture. Not valid before it.
    QDateTime playingSince() const { return m_playingSince; }
    bool menuOpen() const { return m_menuOpen; }
    void setMenuOpen(bool open);
    bool muted() const { return m_muted; }
    void setMuted(bool on);
    // Another window is in front.
    void setAway(bool on);
    void setLoudness();
    QStringList trace() const { return m_trace; }

    std::shared_ptr<PictureFeed> feed() const { return m_feed; }
    std::shared_ptr<InputLink> link() const { return m_engine ? m_engine->input() : nullptr; }
    // The display the stream will be shown on, for its shape and refresh rate.
    void setDisplay(QSize pixels, double hz);
    void setDisplayHdr(bool on) { m_displayHdr = on; }
    void setInput(StreamInput* input) { m_input = input; }
    // The keys that open the menu now, to tell a first player about.
    void setMenuKeys(std::function<QString()> keys) { m_menuKeys = std::move(keys); }

    // Play or Resume. Ignored while a stream is up or on its way: a press that reached a page under
    // the stream must not tear it down.
    Q_INVOKABLE void play(const kumori::Game& g);
    Q_INVOKABLE void cancel();      // backs out before the picture
    Q_INVOKABLE void leave();       // keeps the game running in the cloud
    Q_INVOKABLE void quit();        // ends it
    Q_INVOKABLE void quitRunning(const kumori::Game& g); // ends one that is not open here
    Q_INVOKABLE void retry();
    Q_INVOKABLE void retrySafe();
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void changeStream(int lines, int fps, int mbps);
    Q_INVOKABLE void refreshPicture();
    Q_INVOKABLE void renew();       // the same game over a new way through the network
    // Whether the plan has this mode, and what to say beside it: "Not in your plan", "Shown at 60 Hz".
    Q_INVOKABLE bool modeAllowed(int lines, int fps) const;
    Q_INVOKABLE QString modeNote(int lines, int fps) const;
    Q_INVOKABLE bool hdrAllowed() const;
    Q_INVOKABLE bool framesAllowed(const QString& frames) const;
    Q_INVOKABLE bool scalingAllowed() const { return plan::scaling(m_app->membership()); }
    Q_INVOKABLE bool raysAllowed() const { return plan::rays(m_app->membership()); }
    Q_INVOKABLE bool framingAllowed() const { return plan::framing(m_app->membership()); }
    Q_INVOKABLE bool finerHudAllowed() const { return plan::finerHud(m_app->membership()); }
    Q_INVOKABLE bool keepingAllowed() const { return plan::keepsSettings(m_app->membership()); }
    // Why something is locked: "Not in your plan", or that the plan isn't known.
    Q_INVOKABLE QString lockedNote() const;
    // The highest rate a size can have, up to this one.
    Q_INVOKABLE int rateFor(int lines, int fps) const;
    // All that a mode sets: balanced, cinematic, competitive or saver.
    Q_INVOKABLE QVariantMap streamFor(const QString& mode) const;
    Q_INVOKABLE void useMode(const QString& mode);
    // The picture a game will come up with: "4K", 120. One that is running keeps its own.
    Q_INVOKABLE QVariantMap modeFor(const kumori::Game& g) const;
    // The window is closing. Emits `quitReady` once the session is dealt with.
    void shutDown();
    bool settled() const { return m_ending == 0 && !m_engine; }

    void showFixture(Phase phase, const QString& message, int queue, const Game& g, const StreamStats& s, bool failed, bool takenOver = false);
    void showFixtureWarning(double idleLeft, const QString& shortfall);

signals:
    void phaseChanged();
    void planChanged();
    void gameChanged();
    void statsChanged();
    void shortfallChanged();
    void idleChanged();
    void menuChanged();
    void mutedChanged();
    void notice(const QString& text);
    void linkChanged();
    void quitReady();
    void queueOver(); // there is a rig after waiting for one

private:
    using Obtain = std::function<QCoro::Task<CloudSession>(std::shared_ptr<Cloudmatch>, int run)>;

    void setPhase(Phase p, const QString& message = {}, int queue = 0, int setupMs = -1);
    void note(const QString& stage, const QString& detail = {});
    void touched();

    Mode chosen() const;
    DlssOverrides dlssInPlan() const { return plan::fit(m_app->membership(), m_settings->dlss()); }
    Mode target();
    void start(const Game& g);
    // `instead` is the mode it was just asked for without a picture, when this is the next way to try.
    void resume(const ActiveSession& a, const Game& g, std::optional<Mode> instead = {});
    void sessionEnds(int seconds);
    void heardFromRig(const QJsonObject& message);
    void sayHint();
    void begin(const Game& g, Obtain obtain);
    QCoro::Task<void> work(int run, Obtain obtain);
    QCoro::Task<CloudSession> obtainFresh(std::shared_ptr<Cloudmatch> cm, int run, Game g);
    QCoro::Task<CloudSession> tryLadder(std::shared_ptr<Cloudmatch> cm, int run, LaunchRequest base, QList<Mode> modes);
    QCoro::Task<CloudSession> waitForSeat(std::shared_ptr<Cloudmatch> cm, int run, CloudSession s);
    void followAds(const std::shared_ptr<Cloudmatch>& cm, int run, const CloudSession& s);
    QCoro::Task<void> reportAds(std::shared_ptr<Cloudmatch> cm, int run, CloudSession s);
    LaunchRequest claimRequest(const QString& appId, std::optional<Route> keep, std::optional<Mode> mode);
    void reconnect(const QString& step, std::optional<Mode> mode);

    void connectTo(const CloudSession& s);
    void goLive();
    void tick();
    void judge(double now);
    bool judgeRoute(double now);
    // Whether the pictures have stopped coming, which starts asking why.
    bool quiet(const StreamStats& s, double now);
    QCoro::Task<void> askWhoPlays();
    void taken(const QString& detail);
    // `another` is false where asking for the game in another way could not help.
    void end(const QString& words, const QString& detail, bool failed, bool another = true);
    bool fallBack(const QString& detail);
    bool restartSilent();
    void checkPointer();
    void afterPause(int ms, std::function<void()> then);
    void stopEngine();
    void finish();
    void endForSure(QString id, std::shared_ptr<Cloudmatch> cm, QStringList bases);
    QCoro::Task<void> endLoop(QString id, std::shared_ptr<Cloudmatch> cm, QStringList bases);
    QCoro::Task<void> sweep(Game g, QSet<QString> known);
    std::shared_ptr<Cloudmatch> newCloud();
    void remember(const CloudSession& s);
    // With every address that may know the session.
    ActiveSession placed(ActiveSession a) const;
    std::optional<std::pair<Route, Mode>> recall(const QString& id) const;
    void checkSettled();

    AppModel* m_app;
    Settings* m_settings;
    Pads* m_pads;
    QPointer<StreamInput> m_input;
    std::shared_ptr<PictureFeed> m_feed;
    AdBreak* m_ads;
    bool m_adsBusy = false; // something about them is on its way to the service
    int speakers() const;
    StreamEngine* m_engine = nullptr;
    QFuture<void> m_closing;
    QElapsedTimer m_closedAt, m_clock;
    std::shared_ptr<Cloudmatch> m_cloud;
    int m_run = 0; // goes up with every attempt; older work lets go

    Phase m_phase = Phase::None;
    QString m_message;
    bool m_inLine = false;
    int m_queue = 0, m_setupMs = -1;
    bool m_failed = false, m_takenOver = false, m_menuOpen = false, m_muted = false, m_away = false;
    Game m_game;
    CloudSession m_session;
    std::optional<ActiveSession> m_resumed;
    StreamStats m_stats;
    QString m_pending; // said when the picture comes up

    QSize m_displaySize{1920, 1080};
    double m_displayHz = 60;
    QMetaObject::Connection m_refresh;
    void setRefresh(double hz);

    Route m_route = Route::Web;
    QString m_place; // the region that gave the rig
    Mode m_asked;
    int m_mbps = 0;
    bool m_reflex = true;
    QJsonObject m_dlssAsked;
    QJsonObject m_dlssState; // empty until the rig says something about it
    bool m_fresh = false, m_claimed = false, m_safe = false;
    bool m_noNative = false;
    bool m_notEntitled = false, m_plainRefused = false; // the account was turned down, and so at 1080p at 60 fps with nothing on top
    bool m_pickedUp = false; // the game was running before Play was pressed here
    bool wantsDeep(Mode m) const;
    bool m_deep = false; // this stream was asked for with ten bits
    bool wantsHdr(Mode m) const;
    bool m_displayHdr = false, m_hdr = false, m_noHdr = false; // the display shows it now, this stream has it, this game goes without
    int m_way = 0, m_waysTried = 0; // how the native stream is started, see EngineConfig
    bool m_pointerDone = false; // the log has it
    int m_nativeCeiling = 0;
    QString m_codecInstead;
    bool m_everLive = false, m_answered = false, m_restarted = false;
    QSet<QString> m_known;

    QTimer m_watchdog, m_ticker;
    QDateTime m_liveSince, m_pictureSince;
    QDateTime m_playingSince; // the game's first picture; a reconnect or a change of mode keeps it
    // What a picture last came up with in this launch. A reconnect that fails says nothing against
    // a way in that has worked.
    std::optional<std::pair<Route, Mode>> m_worked;
    bool m_workedDeep = false, m_workedHdr = false;
    float loudness() const;
    std::optional<double> sessionSeconds() const;
    QDateTime m_sessionSince, m_sessionEnds; // where known: when it began, and when the rig said it ends
    int m_endMark = 0; // of the last "Your session ends in"
    std::function<QString()> m_menuKeys;
    qint64 m_lastPresented = 0;
    double m_lastPresentedAt = 0;
    qint64 m_lastPackets = 0;
    double m_packetsAt = 0; // when the last ones came
    double m_heldAt = 0;    // and the last ones with the rig not hung up
    bool m_asking = false;
    int m_unlisted = 0; // times in a row that the server did not know the session
    int m_ticks = 0;
    int m_sizeChecks = 0;
    FrameHealth m_health;
    QString m_shortfallWords;
    bool m_lowSaid = false;
    RouteHealth m_routeHealth;
    double m_touchedAt = 0;
    bool m_routeSaid = false;
    IdleClock m_idle;
    double m_idleLeft = -1;
    std::int64_t m_inputSeen = 0;
    QSet<int> m_warned;
    int m_ending = 0;
    bool m_shutting = false;
    QStringList m_trace;
};

} // namespace kumori
