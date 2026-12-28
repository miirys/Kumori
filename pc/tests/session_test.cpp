// Going back to a running game and ending one, against pretend session services on this computer.
// Each service is one address: the rig, the control address from the list, or the region. It shows
// which of them Kumori asks and what it makes of the answers, and nothing about NVIDIA's own.

#include "app/StreamHealth.h"
#include "core/Settings.h"
#include "gfn/Cloudmatch.h"
#include "gfn/Launch.h"
#include "pretend.h"
#include "stream/nvst/Handshake.h"

#include <QCoroTask>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace {

struct Reply {
    int http = 200;
    QByteArray body;
};

const Reply Unknown{404, "{}"};

Reply session(int status, bool native = false)
{
    QJsonArray places;
    if (native) places << QJsonObject{{u"usage"_s, 16}, {u"port"_s, 322}, {u"ip"_s, u"127.0.0.1"_s}};
    return {200, QJsonDocument(QJsonObject{{u"requestStatus"_s, QJsonObject{{u"statusCode"_s, 1}}},
                                           {u"session"_s, QJsonObject{{u"sessionId"_s, u"s1"_s}, {u"status"_s, status}, {u"connectionInfo"_s, places}}}}).toJson(QJsonDocument::Compact)};
}

Reply refusal(int http, int status, const char* words)
{
    return {http, QByteArray("{\"requestStatus\":{\"statusCode\":") + QByteArray::number(status) + ",\"statusDescription\":\"" + words + "\"}}"};
}

struct Service {
    QSslServer server;
    QByteArrayList asked; // the methods, in order
    std::function<Reply(const QByteArray& method, int nth)> answer;

    explicit Service(const QString& folder)
    {
        QFile c(folder + u"/cert.pem"_s), k(folder + u"/key.pem"_s);
        if (!c.open(QIODevice::ReadOnly) || !k.open(QIODevice::ReadOnly)) return;
        auto tls = QSslConfiguration::defaultConfiguration();
        tls.setLocalCertificate(QSslCertificate(&c));
        tls.setPrivateKey(QSslKey(&k, QSsl::Ec));
        tls.setPeerVerifyMode(QSslSocket::VerifyNone);
        server.setSslConfiguration(tls);
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::pendingConnectionAvailable, &server, [this] {
            auto* s = server.nextPendingConnection();
            QObject::connect(s, &QTcpSocket::readyRead, s, [this, s, buffer = QByteArray()]() mutable {
                buffer += s->readAll();
                const auto head = buffer.indexOf("\r\n\r\n");
                if (head < 0) return;
                qsizetype length = 0;
                for (const auto& line : buffer.first(head).split('\n')) if (line.toLower().startsWith("content-length:")) length = line.sliced(15).trimmed().toLongLong();
                if (buffer.size() < head + 4 + length) return;
                const QByteArray method = buffer.first(buffer.indexOf(' '));
                buffer.clear();
                const int nth = int(asked.count(method));
                asked << method;
                const Reply r = answer ? answer(method, nth) : Unknown;
                s->write("HTTP/1.1 " + QByteArray::number(r.http) + " X\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(r.body.size()) + "\r\n\r\n" + r.body);
            });
        });
    }
    QString host() const { return u"127.0.0.1:%1"_s.arg(server.serverPort()); }
};

class SessionTest : public QObject {
    Q_OBJECT

    QTemporaryDir m_dir;
    std::unique_ptr<Service> rig, control, region;

    std::shared_ptr<Cloudmatch> cloud()
    {
        return std::make_shared<Cloudmatch>([](bool) -> QCoro::Task<QString> { co_return u"token"_s; }, u"client"_s, u"device"_s);
    }
    ActiveSession active() const { return {u"s1"_s, u"100"_s, 3, u"https://"_s + region->host() + u"/"_s, rig->host(), {control->host()}}; }
    CloudSession claim(Route way = Route::Web)
    {
        LaunchRequest r;
        r.mode = {1920, 1080, 60};
        r.route = way;
        return QCoro::waitFor(cloud()->claim(active(), r, false, true));
    }

private slots:
    void namesRigs()
    {
        QCOMPARE(rigName(u"4080h / L40S"_s), u"RTX 4080"_s);
        QCOMPARE(rigName(u"RTX_5080"_s), u"RTX 5080"_s);
        QCOMPARE(rigName(u"L40S"_s), u"RTX 4080"_s);
        QCOMPARE(rigName(u"Some_New  Card"_s), u"Some New Card"_s);
        QCOMPARE(rigName({}), QString());
    }
    void savesGameSettings()
    {
        for (const bool on : {true, false}) {
            LaunchRequest r;
            r.mode = {1920, 1080, 60};
            r.saveSettings = on;
            for (const Route route : {Route::Native, Route::Web}) {
                r.route = route;
                QCOMPARE(sessionBody(r, u"d"_s, false).value(u"enablePersistingInGameSettings"_s).toBool(), on);
            }
        }
    }

    // What NVIDIA's own app sends for the same choices.
    void dlssIsAskedFor()
    {
        QSettings(QSettings::IniFormat, QSettings::UserScope, u"kumori"_s, u"kumori"_s).clear();
        Settings s;
        QCOMPARE(s.dlss().json(), (QJsonObject{{u"srMode"_s, 0}, {u"srModel"_s, 0}, {u"srScale"_s, 100}, {u"rrModel"_s, 0}, {u"fgMode"_s, 0}, {u"fgModel"_s, 0}, {u"fgMultiplier"_s, 0}}));
        const QList<std::pair<QString, int>> presets{{u"a"_s, 2}, {u"f"_s, 7}, {u"j"_s, 11}, {u"k"_s, 12}, {u"l"_s, 13}, {u"m"_s, 14}};
        for (const auto& [name, number] : presets) {
            s.setDlssModel(name);
            QCOMPARE(s.dlss().json()[u"srModel"_s].toInt(), number);
        }
        s.setDlssQuality(u"custom"_s);
        s.setDlssScale(58);
        s.setDlssRays(u"d"_s);
        s.setDlssFrames(u"x6"_s);
        QCOMPARE(s.dlss().json(), (QJsonObject{{u"srMode"_s, 6}, {u"srModel"_s, 14}, {u"srScale"_s, 58}, {u"rrModel"_s, 5}, {u"fgMode"_s, 1}, {u"fgModel"_s, 1}, {u"fgMultiplier"_s, 6}}));
        s.setDlssFramesModel(u"game"_s);
        QCOMPARE(s.dlss().json()[u"fgMultiplier"_s].toInt(), 0);
    }
    void olderDlssSettings()
    {
        QSettings store(QSettings::IniFormat, QSettings::UserScope, u"kumori"_s, u"kumori"_s);
        store.clear();
        store.setValue("dlssRays", true);
        store.setValue("dlssFrames", u"x4"_s);
        store.sync();
        Settings s;
        QCOMPARE(s.dlssRays(), u"recommended"_s);
        QCOMPARE(s.dlssFramesModel(), u"recommended"_s);
        QCOMPARE(s.dlssFrames(), u"x4"_s);
    }
    void modesAndProfiles()
    {
        QSettings(QSettings::IniFormat, QSettings::UserScope, u"kumori"_s, u"kumori"_s).clear();
        const QVariantMap fast{{u"lines"_s, 1080}, {u"fps"_s, 360}, {u"bitrate"_s, 0}, {u"codec"_s, u"auto"_s}, {u"upscaling"_s, u"standard"_s}, {u"hudSharpness"_s, false}, {u"hdr"_s, false}, {u"reflex"_s, true}};
        {
            Settings s;
            QCOMPARE(s.streamMode(), QString());
            s.setLines(1440);
            s.setFps(120);
            s.setHdr(true);
            s.useStream(u"competitive"_s, fast);
            QVERIFY(!s.hdr());
            QCOMPARE(s.streamMode(), u"competitive"_s);
            QCOMPARE(s.fps(), 360);
            // Any change makes it a custom one, and undoing the change brings the mode back.
            s.setFps(240);
            QCOMPARE(s.streamMode(), QString());
            s.setFps(360);
            QCOMPARE(s.streamMode(), u"competitive"_s);
            s.setHdr(true);
            QCOMPARE(s.streamMode(), QString());
            s.setHdr(false);
            QCOMPARE(s.streamMode(), u"competitive"_s);
            s.useCustom();
            QCOMPARE(s.lines(), 1440);
            QCOMPARE(s.fps(), 120);
            QVERIFY(s.hdr());
            s.saveProfile(u"  Couch / TV "_s);
            QCOMPARE(s.streamMode(), u"saved/Couch / TV"_s);
            s.useStream(u"competitive"_s, fast);
        }
        Settings s; // and after a restart
        QCOMPARE(s.streamMode(), u"competitive"_s);
        s.useProfile(u"Couch / TV"_s);
        QCOMPARE(s.streamMode(), u"saved/Couch / TV"_s);
        QCOMPARE(s.lines(), 1440);
        QVERIFY(s.hdr());
        s.deleteProfile(u"Couch / TV"_s);
        QVERIFY(s.streamProfiles().isEmpty());
        QCOMPARE(s.streamMode(), QString());
        QCOMPARE(s.lines(), 1440);
        // One from before there was HDR has none, and keeps its name.
        QVariantMap older = fast;
        older.remove(u"hdr"_s);
        s.useStream(u"competitive"_s, older);
        QVERIFY(!s.hdr());
        s.keep("streamModeValues", older);
        QCOMPARE(s.streamMode(), u"competitive"_s);
        s.setHdr(true);
        QCOMPARE(s.streamMode(), QString());
    }

    void initTestCase()
    {
        trustIdentity(m_dir.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir.path());
    }
    void asksForHdr()
    {
        LaunchRequest r;
        r.mode = {2560, 1440, 120};
        r.route = Route::Native;
        r.tenBit = true;
        const auto body = [&](bool hdr) {
            r.hdr = hdr;
            auto b = sessionBody(r, u"d"_s, false);
            b.remove(u"metaData"_s); // has a new name in it every time
            return b;
        };
        const auto off = body(false);
        auto on = body(true);
        const auto monitor = [](const QJsonObject& b) { return b.value(u"clientRequestMonitorSettings"_s).toArray().first().toObject(); };
        QCOMPARE(off.value(u"sdrHdrMode"_s).toInt(), 0);
        QCOMPARE(monitor(off).value(u"sdrHdrMode"_s).toInt(), 0);
        QVERIFY(monitor(off).value(u"displayData"_s).isNull());
        QCOMPARE(on.value(u"sdrHdrMode"_s).toInt(), 1);
        QCOMPARE(monitor(on).value(u"sdrHdrMode"_s).toInt(), 1);
        QVERIFY(monitor(on).value(u"displayData"_s).isObject());
        // The rig's own HDR for games that have none is something else.
        QCOMPARE(on.value(u"requestedStreamingFeatures"_s).toObject().value(u"trueHdr"_s), QJsonValue(false));
        QCOMPARE(on.value(u"requestedStreamingFeatures"_s), off.value(u"requestedStreamingFeatures"_s));
        // And nothing else is different.
        on[u"sdrHdrMode"_s] = 0;
        on[u"clientRequestMonitorSettings"_s] = off.value(u"clientRequestMonitorSettings"_s);
        QCOMPARE(on, off);
    }
    void announcesHdr()
    {
        nvst::Announced a;
        a.mode = {2560, 1440, 120};
        a.codec = Codec::Hevc;
        a.deep = true;
        const auto lines = [&](bool hdr) { a.hdr = hdr; return nvst::announcement(a).split('\n'); };
        const auto off = lines(false), on = lines(true);
        QCOMPARE(on.size(), off.size());
        QByteArrayList before, after;
        for (int i = 0; i < off.size(); ++i) if (on[i] != off[i]) before << off[i].trimmed(), after << on[i].trimmed();
        QCOMPARE(before, QByteArrayList({"a=x-nv-video[0].dynamicRangeMode:0", "a=x-nv-video[0].encoderHdrCscMode:4", "a=x-nv-video[0].dx9EnableHdr:0"}));
        QCOMPARE(after, QByteArrayList({"a=x-nv-video[0].dynamicRangeMode:1", "a=x-nv-video[0].encoderHdrCscMode:5", "a=x-nv-video[0].dx9EnableHdr:1"}));
        QVERIFY(on.join('\n').contains("video[0].bitDepth:10"));
    }

    void init()
    {
        rig = std::make_unique<Service>(m_dir.path());
        control = std::make_unique<Service>(m_dir.path());
        region = std::make_unique<Service>(m_dir.path());
    }

    void lowFrameRate()
    {
        const auto why = &FrameHealth::why;
        // Over the browser route a rig repeats pictures to hold the rate, so fewer is a fault.
        QCOMPARE(why(120, 81, 81, 240, false), Shortfall::Arriving);
        // A native one follows the game, down to half the rate.
        QCOMPARE(why(120, 81, 81, 240, true), Shortfall::None);
        QCOMPARE(why(120, 50, 50, 240, true), Shortfall::Arriving);
        // What arrives and is not shown is this computer's doing either way.
        QCOMPARE(why(120, 60, 100, 240, true), Shortfall::Dropping);
        QCOMPARE(why(120, 60, 120, 240, false), Shortfall::Dropping);
        // A 60 Hz display shows 60 of 100, and that is all it can.
        QCOMPARE(why(120, 60, 100, 60, true), Shortfall::None);
    }

    void theRigItself()
    {
        rig->answer = [](const QByteArray&, int) { return session(3); };
        QVERIFY(claim().ready());
        QVERIFY(control->asked.isEmpty());
        QVERIFY(region->asked.isEmpty());
    }
    // What the first log of a game that could not be gone back to showed.
    void aRigThatForgot()
    {
        control->answer = [](const QByteArray& m, int n) { return session(m == "GET" && n < 2 ? 4 : 3); };
        const auto s = claim();
        QVERIFY(s.ready());
        QCOMPARE(s.controlBase, u"https://"_s + control->host());
        QVERIFY(!rig->asked.contains("PUT"));
    }
    void aRigThatIsGone()
    {
        rig->server.close();
        region->answer = [](const QByteArray&, int) { return session(2); };
        QVERIFY(claim().ready());
    }
    void nobodyKnowsItUntilItIsClaimed()
    {
        region->answer = [this](const QByteArray& m, int) { return m == "PUT" || region->asked.contains("PUT") ? session(3) : Unknown; };
        QVERIFY(claim().ready());
        QVERIFY(rig->asked.contains("PUT"));
    }
    // After a crash nobody has told the rig that the player left.
    void stillBeingPlayed()
    {
        rig->answer = [](const QByteArray& m, int) { return m == "PUT" ? refusal(400, 34, "SESSION_NOT_PAUSED") : session(3); };
        QVERIFY(claim().ready());
        QCOMPARE(rig->asked.count("PUT"), 1);
    }
    void oneRefusesAndAnotherTakesIt()
    {
        rig->answer = [](const QByteArray& m, int) { return m == "PUT" ? refusal(400, 5, "INVALID_REQUEST") : session(3); };
        control->answer = [](const QByteArray&, int) { return session(3); };
        QVERIFY(claim().ready());
        QVERIFY(control->asked.contains("PUT"));
    }
    void nativeWaitsForItsAddress()
    {
        rig->answer = [](const QByteArray& m, int n) { return session(3, m == "GET" && n >= 2); };
        QVERIFY(!claim(Route::Native).nativeEndpoints.isEmpty());
    }
    void reallyOver()
    {
        try {
            claim();
            QFAIL("an ended session was taken over");
        } catch (const SessionError& e) {
            QVERIFY(e.ended());
        }
        for (const auto* s : {rig.get(), control.get(), region.get()}) QVERIFY(s->asked.contains("PUT"));
    }
    void finishedSessionIsNotFollowed()
    {
        rig->answer = [](const QByteArray&, int) { return session(7); };
        QVERIFY_THROWS_EXCEPTION(SessionError, claim());
    }
    void endingAsksThemAll()
    {
        region->answer = [](const QByteArray&, int) { return Reply{200, "{\"requestStatus\":{\"statusCode\":1}}"}; };
        QVERIFY(QCoro::waitFor(cloud()->end(u"s1"_s, Cloudmatch::endBases(active()))));
        QVERIFY(region->asked.contains("DELETE"));
    }

    void routeThatLosesPackets()
    {
        RouteHealth r;
        r.begin(100);
        // One burst, however long its run of pictures, says nothing. Neither do few and far between.
        QVERIFY(!r.update(110, 40));
        for (int i = 1; i < 12; ++i) QVERIFY(!r.update(110 + i * 15, 40 + i));
        // One every five seconds does.
        r.begin(400);
        bool bad = false;
        for (int i = 1; i <= 6; ++i) QCOMPARE(bad = r.update(400 + i * 5, i), i == 6);
        // And it is over a minute after the last.
        QVERIFY(!r.update(491, 6));

        // Another way is only taken before a first touch, or behind another window.
        QVERIFY(r.free(430, 380, false));
        QVERIFY(r.free(430, 402, false));
        QVERIFY(!r.free(403, 402, false));
        QVERIFY(!r.free(430, 410, false));
        QVERIFY(!r.free(470, 380, false));
        QVERIFY(r.free(700, 690, true));
        QVERIFY(!r.free(700, 698, true));
        // Not again right away, and no more than twice.
        r.taken(700);
        r.begin(703);
        QVERIFY(!r.free(720, 690, false));
        QVERIFY(r.free(1010, 900, true));
        r.taken(1010);
        QVERIFY(!r.free(2000, 1000, true));
    }
};

} // namespace

QTEST_MAIN(SessionTest)
#include "session_test.moc"
