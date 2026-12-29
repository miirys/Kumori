// Play, from the press to the pointer: the real Player and both engines, against pretend session
// services and the rigs of rig.cpp and webrig.cpp, which have to be built beside this one.
//
//   CLIP=clip.h264 start_test
//
// It shows what Kumori does with each kind of rig. Which kind NVIDIA's are, only a real one shows.

#include "app/AppModel.h"
#include "app/Player.h"
#include "core/Http.h"
#include "pads/Pads.h"
#include "pretend.h"
#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"
#include "stream/media/VideoDecoder.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QProcess>
#include <QSemaphore>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <csignal>
#include <mutex>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace kumori {

// What the log said about the ways to the rig.
static std::mutex s_waysLock;
static QStringList s_ways;
static QtMessageHandler s_handler;

class StartTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    QSslServer m_cloud;
    QStringList m_asked; // "POST native", "PUT web", "DELETE"
    std::vector<std::unique_ptr<QProcess>> m_rigs;
    QByteArray m_said;      // everything the rigs wrote
    QByteArray m_pointer;   // POINTER for the native rigs
    QByteArray m_kept;      // what the last one kept of its pointer settings
    bool m_alive = false;
    int m_status = 3, m_checksUntilReturn = 0;
    QString m_rigMode;
    bool m_deep = false;     // ten bits were asked for, and the service agrees to them
    bool m_deepFails = false; // but the rig sends no picture then
    bool m_hdr = false;      // the same for HDR
    bool m_hdrFails = false, m_hdrDeclined = false;
    bool m_nobody = false;   // there is a session, but nothing listens where it is said to be
    QString m_clip;
    QJsonArray m_ads; // while there are any the queue stands still
    int m_provider = 0;
    QJsonArray m_told; // what became of them
    QJsonObject m_place;

    std::unique_ptr<Settings> settings;
    std::unique_ptr<AppModel> model;
    std::unique_ptr<Pads> pads;
    std::unique_ptr<Player> player;
    QTimer m_draw;

    // A rig for the route that was asked for. Each connection gets a new process, and a native one
    // starts with the pointer settings the one before was left with.
    void makeRig(bool native)
    {
        if (!m_rigs.empty()) {
            m_rigs.back()->waitForFinished(1500);
            read(*m_rigs.back());
        }
        auto p = std::make_unique<QProcess>();
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(u"POINTER"_s, QString::fromUtf8(m_pointer));
        if (!m_rigMode.isEmpty()) env.insert(u"RIG"_s, m_rigMode);
        if (native && !m_kept.isEmpty()) env.insert(u"KEPT"_s, QString::fromUtf8(m_kept));
        if ((m_deep && m_deepFails) || (m_hdr && m_hdrFails)) env.insert(u"RIG"_s, u"silent"_s);
        p->setProcessEnvironment(env);
        const QString beside = QCoreApplication::applicationDirPath(), clip = m_clip;
        if (native) p->start(beside + u"/rig"_s, {u"--serve"_s, clip, m_dir.path(), u"0"_s, u"0"_s});
        else p->start(beside + u"/webrig"_s, {u"--serve"_s, clip, m_dir.path()});
        p->waitForReadyRead(5000);
        const int port = p->readAllStandardOutput().split(' ').first().trimmed().toInt();
        if (native) m_place = {{u"usage"_s, 16}, {u"port"_s, port}, {u"ip"_s, u"127.0.0.1"_s}};
        else m_place = {{u"usage"_s, 14}, {u"port"_s, port}, {u"ip"_s, u"127.0.0.1"_s}, {u"resourcePath"_s, u"wss://127.0.0.1:%1/nvst"_s.arg(port)}};
        if (m_nobody) p->kill(), p->waitForFinished();
        m_rigs.push_back(std::move(p));
    }
    void read(QProcess& p)
    {
        const QByteArray text = p.readAllStandardError();
        m_said += text;
        for (const auto& line : text.split('\n')) if (line.startsWith("rig: keeps ")) m_kept = line.sliced(11);
    }

    QByteArray answer(const QByteArray& method, const QByteArray& head, const QByteArray& body)
    {
        if (method == "DELETE") m_alive = false;
        if (head.startsWith("GET /ad.mp4")) {
            QFile film(u":/ad.mp4"_s);
            return film.open(QIODevice::ReadOnly) ? film.readAll() : QByteArray();
        }
        if (const auto told = QJsonDocument::fromJson(body).object(); told[u"action"_s].toInt() == 6) {
            for (const auto& u : told[u"adUpdates"_s].toArray()) {
                m_told << u;
                if (u[u"adAction"_s].toInt() >= 4) m_ads = {};
            }
            return R"({"requestStatus":{"statusCode":1}})";
        }
        if (method == "POST" || method == "PUT") {
            const bool native = !body.contains("GSStreamerType");
            m_asked << QString::fromUtf8(method) + (native ? u" native"_s : u" web"_s);
            m_alive = true;
            m_deep = body.contains("\"bitDepth\":1");
            m_hdr = body.contains("\"sdrHdrMode\":1") && !m_hdrDeclined;
            makeRig(native);
        } else if (method != "GET") {
            m_asked << QString::fromUtf8(method);
        }
        const QJsonObject s{{u"sessionId"_s, u"s1"_s}, {u"sessionRequestData"_s, QJsonObject{{u"appId"_s, u"100"_s}}}, {u"sessionAdsRequired"_s, !m_ads.isEmpty()}, {u"sessionAds"_s, m_ads}, {u"adProvider"_s, m_provider}, {u"status"_s, !m_alive ? 0 : m_ads.isEmpty() ? m_status : 1}, {u"connectionInfo"_s, QJsonArray{m_place}}, {u"finalizedStreamingFeatures"_s, QJsonObject{{u"bitDepth"_s, m_deep ? 1 : 0}}}, {u"monitorSettings"_s, QJsonArray{QJsonObject{{u"sdrHdrMode"_s, m_hdr ? 1 : 0}}}},
                            {u"iceServerConfiguration"_s, QJsonObject{{u"iceServers"_s, QJsonArray{QJsonObject{{u"urls"_s, u"stun:127.0.0.1:9"_s}}}}}}};
        return QJsonDocument(QJsonObject{{u"requestStatus"_s, QJsonObject{{u"statusCode"_s, 1}}}, {u"session"_s, s}, {u"sessions"_s, m_alive ? QJsonArray{s} : QJsonArray()}}).toJson(QJsonDocument::Compact);
    }

    static Game game()
    {
        Game g;
        g.id = u"100"_s;
        g.title = u"A game"_s;
        return g;
    }
    bool wait(auto done, int ms) { return QTest::qWaitFor(done, ms); }
    bool live() const { return player->phase() == Player::Phase::Live; }
    QString trace() const { return player->trace().join(u'\n'); }

    void open()
    {
        settings = std::make_unique<Settings>();
        settings->keep("lines", 1440);
        settings->keep("fps", 60);
        settings->keep("codec", u"h264"_s);
        settings->keep("menuHintShown", true);
        model = std::make_unique<AppModel>(settings.get());
        model->m_fixtures = true;
        model->m_base = u"https://127.0.0.1:%1/"_s.arg(m_cloud.serverPort());
        model->m_tokens.access = u"token"_s;
        model->m_tokens.expiresAt = QDateTime::currentDateTimeUtc().addDays(1);
        model->setPlan(plan::State::Known, plan::parse(J::parse(R"({"membershipTier":"ULTIMATE"})")));
        model->m_clientCheckedAt = QDateTime::currentDateTimeUtc();
        pads = std::make_unique<Pads>();
        player = std::make_unique<Player>(model.get(), settings.get(), pads.get());
        player->setMuted(true);
    }
    void close()
    {
        player.reset();
        pads.reset();
        model.reset();
        settings.reset();
    }

    static QByteArray playedList(const char* state) { return QByteArray("{\"state\":\"") + state + "\"}"; }
    void askFor(const char* file)
    {
        m_ads = {QJsonObject{{u"adId"_s, u"ad1"_s}, {u"adState"_s, 1}, {u"adLengthInSeconds"_s, 3},
                             {u"adMediaFiles"_s, QJsonArray{QJsonObject{{u"encodingProfile"_s, u"mp4deinterlaced720p"_s}, {u"mediaFileUrl"_s, u"https://127.0.0.1:%1/%2"_s.arg(m_cloud.serverPort()).arg(QLatin1String(file))}}}}}};
    }

private slots:
    void initTestCase()
    {
        if (!QFile::exists(qEnvironmentVariable("CLIP"))) QSKIP("CLIP names no file");
        QStandardPaths::setTestModeEnabled(true);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
        trustIdentity(m_dir.path());
        hardware::describe({.name = u"none"_s, .software = true});
        hardware::look();
        QFile c(m_dir.filePath(u"cert.pem"_s)), k(m_dir.filePath(u"key.pem"_s));
        QVERIFY(c.open(QIODevice::ReadOnly) && k.open(QIODevice::ReadOnly));
        auto tls = QSslConfiguration::defaultConfiguration();
        tls.setLocalCertificate(QSslCertificate(&c));
        tls.setPrivateKey(QSslKey(&k, QSsl::Ec));
        tls.setPeerVerifyMode(QSslSocket::VerifyNone);
        m_cloud.setSslConfiguration(tls);
        QVERIFY(m_cloud.listen(QHostAddress::LocalHost));
        connect(&m_cloud, &QTcpServer::pendingConnectionAvailable, this, [this] {
            auto* s = m_cloud.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [this, s, buffer = QByteArray()]() mutable {
                buffer += s->readAll();
                const auto head = buffer.indexOf("\r\n\r\n");
                if (head < 0) return;
                qsizetype length = 0;
                for (const auto& line : buffer.first(head).split('\n')) if (line.toLower().startsWith("content-length:")) length = line.sliced(15).trimmed().toLongLong();
                if (buffer.size() < head + 4 + length) return;
                const QByteArray whole = std::exchange(buffer, {});
                const QByteArray out = answer(whole.first(whole.indexOf(' ')), whole.first(head), whole.sliced(head + 4));
                const auto reply = [s, out] { s->write("HTTP/1.1 200 X\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out); };
                if (m_checksUntilReturn && whole.startsWith("GET /v2/session ") && !--m_checksUntilReturn) {
                    ::kill(pid_t(m_rigs.back()->processId()), SIGCONT);
                    m_alive = true;
                    QTimer::singleShot(250, s, reply);
                } else reply();
            });
        });
        connect(&m_draw, &QTimer::timeout, this, [this] {
            bool more = false;
            if (player && player->feed()->take(more)) player->feed()->shown();
        });
        m_draw.start(5);
    }
    void init()
    {
        QFile::remove(m_dir.filePath(u"kumori/kumori.ini"_s));
        m_asked.clear();
        m_said.clear();
        m_kept.clear();
        m_pointer.clear();
        m_rigMode.clear();
        m_status = 3;
        m_checksUntilReturn = 0;
        m_deep = m_deepFails = m_hdr = m_hdrFails = m_hdrDeclined = m_nobody = false;
        m_clip = qEnvironmentVariable("CLIP");
        m_ads = m_told = {};
        m_provider = 0;
        open();
    }
    void cleanup()
    {
        if (QTest::currentTestFailed()) qWarning().noquote() << trace() << '\n' << m_asked << '\n' << m_said;
        if (player) player->leave();
        wait([this] { return !player || player->settled(); }, 3000);
        close();
        for (auto& r : m_rigs) r->kill(), r->waitForFinished();
        m_rigs.clear();
    }

    void missingFromTheCatalogue()
    {
        model->m_listed = {{u"s1"_s, u"100"_s, 3, {}, {}}, {u"s2"_s, u"200"_s, 3, {}, {}}};
        model->showSessions();
        QVERIFY(model->heroRunning());
        QCOMPARE(model->m_banners.count(), 0);
        // The banner shows games all the same, and never an empty place.
        Game game;
        game.id = u"1"_s;
        game.title = u"A game"_s;
        game.hero = u"picture"_s;
        model->m_shelves = {{u"new"_s, u"New"_s, {game}}};
        model->arrange();
        QCOMPARE(model->hero().id, u"1"_s);
        QCOMPARE(model->m_banners.count(), 1);
        QVERIFY(!model->isRunning(model->hero()));
        const auto target = model->bannerToEnd();
        std::reverse(model->m_listed.begin(), model->m_listed.end());
        model->showSessions();
        const auto session = model->sessionFor(target);
        QVERIFY(session);
        QCOMPARE(session->sessionId, u"s1"_s);
        model->hideWhileEnding(u"s1"_s);
        QVERIFY(!model->sessionFor(target));
    }

    void favorites()
    {
        Game a, b;
        a.id = a.title = u"a"_s;
        b.id = b.title = u"b"_s;
        b.favorite = true;
        model->setLibrary({a, b});
        model->markFavorite(a, true);
        QVERIFY(model->isFavorite(a) && model->m_library[0].favorite);
        model->m_libraryFilters.toggle(u"favorite"_s);
        QCOMPARE(model->shown()->count(), 2);
        model->markFavorite(b, false);
        QCOMPARE(model->shown()->count(), 1);
        // The next answer may not know of it yet.
        model->setLibrary({a, b});
        QVERIFY(model->m_library[0].favorite && !model->m_library[1].favorite);
        model->markFavorite(a, false); // and with none left the filter goes too
        QCOMPARE(model->shown()->count(), 2);
        QVERIFY(!model->libraryFilters()->any());
    }

    // Nothing has been played by one who has just signed in, and that is known rather than waited for.
    void historyAfterSigningIn()
    {
        model->m_profile = {u"someone"_s, u"Someone"_s, {}, false};
        QVERIFY(!model->historyChecked());
        model->enter();
        QVERIFY(model->signedIn());
        QVERIFY(wait([this] { return model->historyChecked(); }, 3000));
    }
    void playtimeSignInThatExpired()
    {
        const auto state = [this] { return model->property("accountHistory").toString(); };
        model->heardFromHelper(J::parse(playedList("sign-in")), false);
        QCOMPARE(state(), u"sign-in"_s);
        model->heardFromHelper(J::parse(playedList("ok")), false);
        QCOMPARE(state(), u"ok"_s);
        model->heardFromHelper({}, true); // one failed look says nothing
        QCOMPARE(state(), u"ok"_s);
        model->m_history = PlayHistory::remember({{u"A game"_s, u"2026-01-01T10:00:00.000Z"_s, 600, QDateTime::currentDateTimeUtc(), true}});
        model->heardFromHelper(J::parse(playedList("sign-in")), true);
        QCOMPARE(state(), u"expired"_s);
        QVERIFY(!model->m_history.sessions.isEmpty());
        // Another account has neither the list nor the sign-in.
        model->claimHistory(u"first"_s);
        model->claimHistory(u"second"_s);
        QCOMPARE(state(), u"sign-in"_s);
        QVERIFY(model->m_history.sessions.isEmpty());
    }

    // A new launch waits for the last session to be gone, and then for half a second.
    void afterTheLastSession()
    {
        model->hideWhileEnding(u"old"_s);
        player->play(game());
        QTest::qWait(1250);
        QCOMPARE(player->message(), u"Finishing your last session"_s);
        QVERIFY(m_asked.isEmpty());
        model->doneEnding(u"old"_s);
        QTest::qWait(350);
        QVERIFY(m_asked.isEmpty());
        QVERIFY(wait([this] { return !m_asked.isEmpty(); }, 700));
        QVERIFY(wait([this] { return live(); }, 15000));
        QCOMPARE(m_asked, QStringList{u"POST native"_s});
    }
    // The client token is fetched beside everything else, and only a renewal waits for it.
    void aSignInThatStillWorks()
    {
        // To a place where nobody is, and not to NVIDIA.
        http::manager()->setProxy({QNetworkProxy::HttpProxy, u"127.0.0.1"_s, 9});
        model->m_tokens.client = u"client"_s;
        model->m_clientCheckedAt = {};
        QString got;
        [](AppModel* m, QString* got) -> QCoro::Task<void> { *got = co_await m->serviceToken(); }(model.get(), &got);
        QCOMPARE(got, u"token"_s); // before anything can have answered
        QVERIFY(model->m_freshening.isRunning());
        QVERIFY(wait([this] { return !model->m_freshening.isRunning(); }, 5000));
        QCOMPARE(model->m_tokens.client, u"client"_s); // and the one there was stays
        http::manager()->setProxy(QNetworkProxy::DefaultProxy);
    }
    // Numbers in a name go by how much they are, on a system without a language as well.
    void libraryInOrder()
    {
        const QLocale before;
        QLocale::setDefault(QLocale::c());
        QList<Game> games;
        for (const auto& title : {u"Harbour 100"_s, u"harbour 17"_s, u"Atlas"_s}) {
            Game g;
            g.id = g.title = title;
            games << g;
        }
        model->setLibrary(games);
        QLocale::setDefault(before);
        QCOMPARE(model->library()->at(0).title, u"Atlas"_s);
        QCOMPARE(model->library()->at(1).title, u"harbour 17"_s);
        QCOMPARE(model->library()->at(2).title, u"Harbour 100"_s);
    }

    void adInTheQueue()
    {
        askFor("ad.mp4");
        player->play(game());
        QVERIFY(wait([this] { return player->ads()->showing(); }, 8000));
        QVERIFY(!player->ads()->picture().isNull());
        bool quiet = false;
        connect(player.get(), &Player::phaseChanged, this, [&] { if (player->phase() == Player::Phase::Connecting) quiet = !player->ads()->showing(); });
        QVERIFY(wait([this] { return live(); }, 20000));
        QVERIFY(quiet);
        QCOMPARE(m_told.size(), 2);
        QCOMPARE(m_told[0][u"adAction"_s].toInt(), 1);
        QCOMPARE(m_told[1][u"adAction"_s].toInt(), 4);
        const int watched = m_told[1][u"watchedTimeInMs"_s].toInt();
        QVERIFY2(watched >= 2900 && watched < 3600, QByteArray::number(watched));
    }
    void adThatIsMissing()
    {
        askFor("nothing.mp4");
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 20000));
        QCOMPARE(m_told.size(), 1);
        QCOMPARE(m_told[0][u"adAction"_s].toInt(), 5);
        QCOMPARE(m_told[0][u"watchedTimeInMs"_s].toInt(), 0);
    }
    void adForABrowser()
    {
        askFor("ad.mp4");
        m_provider = 1;
        player->play(game());
        QVERIFY(wait([this] { return player->phase() == Player::Phase::Ended; }, 8000));
        QVERIFY(player->failed());
        QVERIFY(player->message().contains(u"web browser"));
        QVERIFY(wait([this] { return m_asked.contains(u"DELETE"_s); }, 3000));
        QVERIFY(m_told.isEmpty());
        QCOMPARE(m_asked, QStringList({u"POST native"_s, u"DELETE"_s}));
    }

    void theRigNamesItsPointer()
    {
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        QVERIFY(wait([this] { return trace().contains(u"from the rig"_s); }, 4000));
        read(*m_rigs.back());
        QVERIFY(m_said.contains("channels 555 before PLAY"));
        QVERIFY(m_said.contains("pointer shapes 2"));
    }
    // The stream before had its pointer shown here, and the rig keeps that.
    void settingsLeftChanged()
    {
        m_kept = "0 2";
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"from the rig"_s); }, 15000));
        read(*m_rigs.back());
        QVERIFY(m_said.contains("pointer in the video 3"));
    }
    // Hidden is the game's own doing, and nothing is tried on it.
    void hiddenByTheGame()
    {
        m_pointer = "hidden";
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"hidden"_s); }, 20000));
        QTest::qWait(2000);
        QVERIFY(live());
        QCOMPARE(m_asked, QStringList{u"POST native"_s});
    }
    // Ten bits, which need a video chip and a clip of their own: CLIP_DEEP, in HEVC.
    void tenBits_data()
    {
        QTest::addColumn<bool>("fails");
        QTest::newRow("with a picture") << false;
        QTest::newRow("without one") << true;
    }
    void tenBits()
    {
        QFETCH(bool, fails);
        m_clip = qEnvironmentVariable("CLIP_DEEP");
        if (!QFile::exists(m_clip) || !hardware::decodesDeep(Codec::Hevc, {2560, 1440})) QSKIP("no clip or no chip for it");
        m_deepFails = fails;
        settings->keep("codec", u"hevc"_s);
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 25000));
        for (auto& r : m_rigs) read(*r);
        QVERIFY(m_said.contains("10 bits"));
        QCOMPARE(m_said.contains("8 bits"), fails);
        QCOMPARE(settings->deepFailed(), fails);
        QCOMPARE(m_asked, fails ? QStringList({u"POST native"_s, u"PUT native"_s}) : QStringList{u"POST native"_s});
    }
    void hdr_data()
    {
        QTest::addColumn<QString>("how");
        for (const char* how : {"agreed", "declined", "without a picture", "on a display without it"}) QTest::newRow(how) << QString::fromLatin1(how);
    }
    void hdr()
    {
        QFETCH(QString, how);
        m_clip = qEnvironmentVariable("CLIP_DEEP");
        if (!QFile::exists(m_clip) || !hardware::decodesDeep(Codec::Hevc, {2560, 1440})) QSKIP("no clip or no chip for it");
        m_hdrDeclined = how == u"declined";
        m_hdrFails = how == u"without a picture";
        settings->setHdr(true);
        settings->keep("codec", u"auto"_s);
        player->setDisplayHdr(how != u"on a display without it");
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 25000));
        for (auto& r : m_rigs) read(*r);
        QCOMPARE(player->hdr(), how == u"agreed");
        QCOMPARE(m_said.contains("10 bits in HDR"), how == u"agreed" || m_hdrFails);
        QCOMPARE(m_said.contains("10 bits\n"), how != u"agreed");
        QCOMPARE(m_asked, m_hdrFails ? QStringList({u"POST native"_s, u"PUT native"_s}) : QStringList{u"POST native"_s});
        QVERIFY(!settings->deepFailed());
    }
    void tenBitsAfterChangingMode()
    {
        const auto deep = qEnvironmentVariable("CLIP_DEEP");
        if (!QFile::exists(deep) || !hardware::decodesDeep(Codec::Hevc, {2560, 1440})) QSKIP("no clip or no chip for it");
        settings->keep("lines", 1080);
        settings->keep("fps", 120);
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        m_deepFails = true;
        m_clip = deep;
        settings->keep("codec", u"hevc"_s);
        player->changeStream(1440, 60, 0);
        QVERIFY(wait([this] { return live(); }, 25000));
        QCOMPARE(player->asked(), QSize(1440, 60));
        QVERIFY(settings->deepFailed());
        QVERIFY(!m_deep);
        QCOMPARE(m_asked, QStringList({u"POST native"_s, u"PUT native"_s, u"PUT native"_s}));
    }
    // With B pictures in CLIP the decoder holds the first one back.
    void firstPicture()
    {
        QFile clip(m_clip);
        QVERIFY(clip.open(QIODevice::ReadOnly));
        const auto pictures = picturesOf(clip.readAll());
        QVERIFY(!pictures.empty());
        QSemaphore ready;
        VideoDecoder::Stamp first;
        VideoDecoder decoder(Codec::H264, {1280, 720}, std::make_shared<PictureFeed>());
        decoder.onDecoded = [&](const VideoDecoder::Stamp& stamp) {
            if (!first.frame) {
                first = stamp;
                ready.release();
            }
        };
        const auto start = PictureFeed::Clock::now();
        for (std::size_t i = 0; i < pictures.size() && i < 12; ++i) {
            const auto& p = pictures[i];
            decoder.submit({Bytes(p.begin(), p.end()), i == 0, std::uint32_t(i + 1), start + std::chrono::milliseconds(i)});
        }
        QVERIFY(ready.tryAcquire(1, 5000));
        QCOMPARE(first.frame, 1u);
        QCOMPARE(first.bytes, std::uint32_t(pictures.front().size()));
        QCOMPARE(first.came, start);
    }
    void pacingAfterGap()
    {
        m_rigMode = u"gap"_s;
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        QVERIFY(wait([this] {
            read(*m_rigs.back());
            return m_said.contains("pacing after gap");
        }, 6000));
        QVERIFY(!m_said.contains("a wrong pacing report"));
    }
    void changingDisplays()
    {
        StreamStats s;
        s.width = 2560;
        s.height = 1440;
        s.targetFps = 120;
        player->showFixture(Player::Phase::Live, {}, 0, game(), s, false);
        const auto feed = player->feed();
        const auto pair = [&] {
            const auto now = PictureFeed::Clock::now();
            feed->offer({}, {}, now);
            feed->offer({}, {}, now);
            bool more = false;
            feed->take(more, now);
            return more;
        };
        player->setDisplay({}, 120);
        QVERIFY(pair());
        player->setDisplay({}, 60);
        QVERIFY(!pair());
    }
    // All that a rig might do when several ports ask it (rig.cpp has the list), none of which may keep the
    // player out of the game or be held against anything else.
    void severalWays_data()
    {
        QTest::addColumn<QByteArray>("moves");
        QTest::addColumn<int>("slow");
        QTest::addColumn<QString>("line");
        QTest::addColumn<bool>("useless");
        QTest::addColumn<bool>("again");
        QTest::newRow("follows") << QByteArray("1") << 6 << u"went on by number"_s << false << false;
        QTest::newRow("no way is better") << QByteArray("1") << 0 << u"stayed with number"_s << false << false;
        QTest::newRow("keeps to the first") << QByteArray() << 6 << u"stayed with number"_s << true << false;
        QTest::newRow("takes offence") << QByteArray("2") << 0 << u"fell silent"_s << true << true;
        QTest::newRow("pictures stay behind") << QByteArray("3") << 6 << u"back to the first one"_s << true << false;
        QTest::newRow("no picture by another") << QByteArray("4") << 6 << u"back to the first one"_s << true << false;
        QTest::newRow("takes it for another device") << QByteArray("5") << 6 << u"went on by number"_s << true << true;
        QTest::newRow("silent under way") << QByteArray("6") << 6 << u"went on by number"_s << true << true;
    }
    void severalWays()
    {
        QFETCH(QByteArray, moves);
        QFETCH(int, slow);
        QFETCH(QString, line);
        QFETCH(bool, useless);
        QFETCH(bool, again);
        qputenv("MOVES", moves);
        qputenv("SLOW", QByteArray::number(slow));
        const auto after = qScopeGuard([] {
            qunsetenv("MOVES");
            qunsetenv("SLOW");
            qInstallMessageHandler(s_handler);
        });
        s_ways.clear();
        s_handler = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& c, const QString& text) {
            {
                std::scoped_lock hold(s_waysLock);
                if (text.startsWith(u"ways:")) s_ways << text;
            }
            s_handler(type, c, text);
        });
        const auto said = [] {
            std::scoped_lock hold(s_waysLock);
            return s_ways;
        };
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 25000));
        // Whatever the rig minds, the player gets back into the game without doing anything.
        const auto asked = again ? QStringList({u"POST native"_s, u"PUT native"_s}) : QStringList{u"POST native"_s};
        QVERIFY(wait([&] { return m_asked == asked && live(); }, 14000));
        QTest::qWait(4000);
        QVERIFY(live());
        QCOMPARE(m_asked, asked);
        QCOMPARE(trace().contains(u"several ways failed"), again);
        QVERIFY2(said().join(u'\n').contains(line), qPrintable(said().join(u'\n')));
        QCOMPARE(settings->waysUseless(player->zone()), useless);
        QVERIFY(!settings->deepFailed());
        QVERIFY(settings->nativeFailedIn().isEmpty());
        QCOMPARE(player->asked(), QSize(1440, 60));
        // Known by then, so nobody is asked, or else all are once more.
        const auto before = said().size();
        player->renew();
        QVERIFY(wait([&] { return m_asked.size() > asked.size() && live(); }, 15000));
        QCOMPARE(said().size() > before, !useless);
        QTest::qWait(1000);
        QVERIFY(live());
    }
    void takenOver()
    {
        m_rigMode = u"taken"_s;
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        QVERIFY(wait([this] { return player->phase() == Player::Phase::Ended; }, 14000));
        QVERIFY(player->takenOver());
        QVERIFY(player->holdsSession()); // for Play Here
        QTest::qWait(1000);
        QVERIFY(m_alive);
        QCOMPARE(m_asked, QStringList{u"POST native"_s});
    }
    // Its line for words has long been down, so that says nothing about a gap in the pictures.
    void gapWithoutALine()
    {
        m_rigMode = u"mute"_s;
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        QTest::qWait(7000);
        read(*m_rigs.back());
        QVERIFY(m_said.contains("closed its line"));
        QVERIFY(live());
        ::kill(pid_t(m_rigs.back()->processId()), SIGSTOP);
        QTest::qWait(5000);
        ::kill(pid_t(m_rigs.back()->processId()), SIGCONT);
        QTest::qWait(2000);
        QVERIFY(live());
    }
    // The rig falls silent, but the service has the game running: it went to another device.
    void takenWithoutAWord()
    {
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        ::kill(pid_t(m_rigs.back()->processId()), SIGSTOP);
        QVERIFY(wait([this] { return player->phase() == Player::Phase::Ended; }, 18000));
        QVERIFY(player->takenOver());
        QVERIFY(player->holdsSession());
    }
    void overWithoutAWord()
    {
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        m_alive = false;
        ::kill(pid_t(m_rigs.back()->processId()), SIGSTOP);
        QVERIFY(wait([this] { return player->phase() == Player::Phase::Ended; }, 14000));
        QVERIFY(!player->takenOver());
        QVERIFY(!player->failed());
    }
    void paused_data()
    {
        QTest::addColumn<int>("status");
        QTest::newRow("4") << 4;
        QTest::newRow("5") << 5;
        QTest::newRow("6") << 6;
    }
    void paused()
    {
        QFETCH(int, status);
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        m_status = status;
        ::kill(pid_t(m_rigs.back()->processId()), SIGSTOP);
        QVERIFY(wait([this] { return player->phase() == Player::Phase::Ended; }, 14000));
        QVERIFY(player->failed());
        QVERIFY(player->holdsSession());
        QVERIFY(!player->takenOver());
    }
    void pictureBeforeReply()
    {
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        ::kill(pid_t(m_rigs.back()->processId()), SIGSTOP);
        m_alive = false;
        m_checksUntilReturn = 2;
        QVERIFY(wait([this] { return m_alive; }, 12000));
        QTest::qWait(1500);
        QVERIFY(live());
    }
    // A cable that was pulled says nothing about another device.
    void hiccup()
    {
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        ::kill(pid_t(m_rigs.back()->processId()), SIGSTOP);
        QTest::qWait(9500);
        ::kill(pid_t(m_rigs.back()->processId()), SIGCONT);
        QTest::qWait(4000);
        QVERIFY(live());
    }
    // The answer to each try comes from the very socket that is given up with it.
    void nobodyThere()
    {
        m_nobody = true;
        player->play(game());
        QVERIFY(wait([this] { return player->phase() == Player::Phase::Ended; }, 60000));
        QVERIFY(player->failed());
        QVERIFY(m_asked.contains(u"PUT web"_s) || m_asked.contains(u"POST web"_s));
        QTest::qWait(500);
    }
    void closingKeepsTheGame()
    {
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        bool ready = false;
        connect(player.get(), &Player::quitReady, this, [&] { ready = true; });
        player->shutDown();
        QVERIFY(wait([&] { return ready; }, 9000));
        QVERIFY(m_alive);
        QVERIFY(!m_asked.contains(u"DELETE"_s));
    }
};

} // namespace kumori

QTEST_MAIN(kumori::StartTest)
#include "start_test.moc"
