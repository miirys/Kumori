// What NVIDIA says about an account, and what Kumori makes of it. Nothing here asks NVIDIA.

#include "gfn/Ads.h"
#include "app/StoreSignIn.h"
#include "gfn/GameFilter.h"
#include "gfn/Plan.h"
#include "gfn/Stores.h"

#include <QCoroTask>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace {

const Mode Best{3840, 2160, 120}, Full{1920, 1080, 60};

// JSON with ' in place of ", and ` for one inside a text.
J json(QByteArray text) { return J::parse(text.replace('\'', '"').replace('`', "\\\"")); }

Membership read(const char* features, const char* tier = "FREE", const char* resolutions = "[]")
{
    return plan::parse(json("{'membershipTier':'" + QByteArray(tier) + "','features':{'resolutions':" + resolutions + ",'features':" + features + "}}"));
}

DlssOverrides everything()
{
    DlssOverrides d;
    d.srModel = d.srMode = d.rrModel = d.fgModel = 1;
    d.fgMultiplier = 4;
    return d;
}

class AccountTest : public QObject {
    Q_OBJECT

private slots:
    void unknownPlanAsksForTheLeast()
    {
        QVERIFY(plan::mode({}, 1080, 60));
        QVERIFY(plan::mode({}, 720, 60));
        QVERIFY(!plan::mode({}, 1080, 120));
        QVERIFY(!plan::mode({}, 1440, 60));
        QVERIFY(!plan::hdr({}) && !plan::finerHud({}) && !plan::keepsSettings({}));
        QVERIFY(!plan::frames({}, u"x4"_s));
        QVERIFY(plan::frames({}, u"game"_s));
        QCOMPARE(plan::fit({}, Best), Full);
        QCOMPARE(plan::fit({}, Mode{3440, 1440, 120}), Full);
        QCOMPARE(plan::fit({}, Mode{1280, 720, 60}), (Mode{1280, 720, 60}));
        QVERIFY(plan::fit({}, everything()).isDefault());
    }
    void freePlan()
    {
        const auto m = read("[]", "FREE", "[{'widthInPixels':2560,'heightInPixels':1440,'framesPerSecond':60,'isEntitled':false},{'widthInPixels':1920,'heightInPixels':1080,'framesPerSecond':60,'isEntitled':true}]");
        QCOMPARE(m.tier, u"Free"_s);
        QCOMPARE(m.modes.size(), 1);
        QCOMPARE(plan::fit(m, Best), Full);
        QVERIFY(!plan::mode(m, 1440, 60) && !plan::hdr(m));
        QVERIFY(plan::fit(m, everything()).isDefault());
    }
    void nothingEntitledIsNotEverything()
    {
        const auto m = read("[]", "FREE", "[{'widthInPixels':3840,'heightInPixels':2160,'framesPerSecond':120,'isEntitled':false}]");
        QVERIFY(m.modes.isEmpty());
        QCOMPARE(plan::fit(m, Best), Full);
    }
    void withoutFlagsAllCount()
    {
        const auto m = read("[]", "ULTIMATE", "[{'widthInPixels':3840,'heightInPixels':2160,'framesPerSecond':120}]");
        QCOMPARE(plan::fit(m, Best), Best);
    }
    void paidPlansKeepWhatTheyHave()
    {
        const auto ultimate = read("[]", "ULTIMATE");
        QCOMPARE(plan::fit(ultimate, Best), Best);
        QCOMPARE(plan::fit(ultimate, everything()), everything());
        QVERIFY(plan::hdr(ultimate) && plan::frames(ultimate, u"x4"_s) && plan::keepsSettings(ultimate));
        const auto performance = read("[]", "PRIORITY");
        QCOMPARE(performance.tier, u"Performance"_s);
        QCOMPARE(plan::fit(performance, Best).height, 1440);
    }
    void features()
    {
        const auto m = read("[{'key':'HDR_ENABLED','textValue':'false'},{'key':'SUPPORTED_DLSS_OVERRIDE_SR','setValue':['PRESET_K']},{'key':'SUPPORTED_DLSS_OVERRIDE_RR','textValue':'[]'},"
                                 "{'key':'SUPPORTED_DLSS_OVERRIDE_FG','textValue':'true'},{'key':'SUPPORTED_DLSS_FG_MULTIPLIERS','textValue':'[{`value`:`3X`,`isEntitled`:true},{`value`:`4X`,`isEntitled`:false}]'}]", "ULTIMATE");
        QVERIFY(!m.hdr && m.scaling && !m.rays && m.framing);
        QVERIFY(plan::frames(m, u"x3"_s) && !plan::frames(m, u"x4"_s));
        QCOMPARE(plan::fit(m, everything()).fgMultiplier, 0);
        QCOMPARE(read("[{'key':'SUPPORTED_DLSS_FG_MULTIPLIERS','setValue':['3X','4X']}]", "ULTIMATE").frameMultipliers, (QStringList{u"3X"_s, u"4X"_s}));
    }
    void refusalsSayWhich()
    {
        QVERIFY(plan::refused(plan::State::None, {}, false).contains(u"no GeForce NOW membership yet"));
        QVERIFY(plan::refused(plan::State::Unknown, {}, true).contains(u"couldn\u2019t read"));
        QVERIFY(plan::refused(plan::State::Known, u"Free"_s, true).contains(u"won\u2019t help"));
        QVERIFY(!plan::refused(plan::State::Known, u"Free"_s, false).contains(u"won\u2019t help"));
    }

    void filtersLocally()
    {
        const auto g = Game::from(json("{'id':'1','title':'A','genres':['FREE_TO_PLAY','ACTION'],'library':{'favorited':true},'variants':["
            "{'id':'10','appStore':'STEAM','gfn':{'status':'PATCHING','library':{'status':'NOT_OWNED'}}},"
            "{'id':'11','appStore':'EPIC','gfn':{'library':{'status':'MANUAL','lastPlayedDate':'2026-01-01T00:00:00Z'}}},"
            "{'id':'12','appStore':'NONE'}]}"));
        QVERIFY(g && g->favorite);
        QCOMPARE(g->variants[0].status, u"PATCHING"_s);
        const auto lets = [&](GameFilter f) { return f.lets(*g); };
        QVERIFY(lets({}) && lets({.free = true, .owned = true, .favorite = true}));
        QVERIFY(!lets({.unplayed = true}));
        QVERIFY(lets({.stores = {u"EPIC"_s}}));
        QVERIFY(!lets({.stores = {u"STEAM"_s}})); // it is there, but not owned there
        QVERIFY(!lets({.stores = {u"OTHER"_s}}));
        QVERIFY(lets({.stores = {u"STEAM"_s, u"EPIC"_s}}));
        QVERIFY(lets({.genres = {u"ACTION"_s}}));
        QVERIFY(!lets({.genres = {u"ACTION"_s, u"PUZZLE"_s}}));
    }
    void filtersForTheCatalogue()
    {
        const auto text = [](GameFilter f) { return QJsonDocument(f.fields()).toJson(QJsonDocument::Compact); };
        QCOMPARE(text({}), "{}");
        QCOMPARE(text({.free = true}), QByteArray("{'genres':{'hasAll':['FREE_TO_PLAY']}}").replace(char(39), '"'));
        QCOMPARE(text({.owned = true, .rays = true, .stores = {u"STEAM"_s, u"OTHER"_s}, .genres = {u"RACING"_s}}),
            QByteArray("{'genres':{'hasAll':['RACING']},'variants':{'appStore':{'in':['STEAM','NONE']},"
                "'gfn':{'features':{'hasAll':[{'key':'RTX_ENABLED'}]},'library':{'status':{'notEquals':'NOT_OWNED'}}}}}").replace(char(39), '"'));
    }
    void storesOfAnAccount()
    {
        using L = stores::Link;
        const auto all = stores::links(json("{'appStoreDefinitions':["
            "{'store':'XBOX','sortOrder':3,'accountLinkingMetadata':{'isSupported':true},'features':[{'__typename':'AccountLinkingSso','supported':true},{'__typename':'AccountGamesSyncing','supported':true}]},"
            "{'store':'EPIC','sortOrder':1,'features':[{'__typename':'AccountLinkingSso','supported':true},{'__typename':'AccountGamesSyncing','supported':false}]},"
            "{'store':'EA_APP','sortOrder':2,'features':[]},{'store':'UPLAY','sortOrder':9,'features':[{'__typename':'AccountGamesSyncing','supported':true}]},{'store':'NONE','sortOrder':0}],"
            "'userAccount':{'storesData':["
            "{'store':'EPIC','accountLinkingData':null},"
            "{'store':'XBOX','accountLinkingData':{'userDisplayName':'Someone','expiresIn':'-86400','accountSyncingData':{'totalNumberOfSyncedGfnGames':12,'syncState':'SYNC_SUCCESS','syncDate':'2026-12-01T10:00:00.000Z'}}},"
            "{'store':'STEAM','accountLinkingData':{'expiresIn':'-1','accountSyncingData':{'syncState':'SYNC_DENIED'}}}]}}"));
        QCOMPARE(all.size(), 4);
        QVERIFY(all[2].code == u"UPLAY" && !all[2].links && all[2].syncs);
        QCOMPARE(all[0].code, u"EPIC"_s);
        QVERIFY(all[0].state == L::State::Connected && all[0].links && !all[0].syncs && !all[0].games);
        QVERIFY(all[1].state == L::State::Expired && all[1].syncs && all[1].account == u"Someone" && all[1].games == 12 && all[1].synced.isValid());
        QVERIFY(all[3].code == u"STEAM" && all[3].state == L::State::Connected && all[3].sync == L::Sync::Private);
        QVERIFY(stores::links(json("{}")).isEmpty());
    }
    void returnsFromAStore()
    {
        const auto r = [](const char* line) { return stores::returned(QByteArray(line) + "\r\nHost: localhost\r\n\r\n", u"EPIC"_s); };
        QVERIFY(r("GET /?platform=EPIC&expires_in=100 HTTP/1.1").meant);
        QVERIFY(!r("GET /?platform=EPIC&expires_in=100 HTTP/1.1").failed);
        QVERIFY(r("GET /?platform=epic&error=denied HTTP/1.1").failed);
        QVERIFY(!r("GET /?platform=XBOX HTTP/1.1").meant);
        QVERIFY(!r("GET /favicon.ico HTTP/1.1").meant);
        QVERIFY(!r("POST /?platform=EPIC HTTP/1.1").meant);
        QVERIFY(!r("GET http://elsewhere.example/?platform=EPIC HTTP/1.1").meant);
        QVERIFY(!r("").meant);
        QCOMPARE(stores::closingPage(u"EPIC"_s, true).toString(), u"https://static-als.nvidia.com/result?platform=EPIC&ui_locales=en_US&error=accountlink_fail"_s);
    }
    void waitsForTheBrowser()
    {
        StoreSignIn s(u"EPIC"_s);
        QVERIFY(s.listen({0}));
        const auto port = QUrl(s.address()).port();
        QCOMPARE(QUrl(s.address()).host(), u"localhost"_s);
        QSignalSpy done(&s, &StoreSignIn::done);
        const auto ask = [&](const QByteArray& path, bool inTwo = false) {
            QTcpSocket c;
            c.connectToHost(QHostAddress::LocalHost, quint16(port));
            if (!c.waitForConnected(1000)) return QByteArray("refused");
            const QByteArray all = "GET " + path + " HTTP/1.1\r\nHost: localhost\r\n\r\n";
            c.write(inTwo ? all.first(9) : all);
            if (inTwo) {
                QTest::qWait(50);
                c.write(all.sliced(9));
            }
            (void)QTest::qWaitFor([&] { return c.state() == QAbstractSocket::UnconnectedState; }, 2000);
            return c.readAll();
        };
        QVERIFY(ask("/favicon.ico").startsWith("HTTP/1.1 204"));
        QVERIFY(ask("/?platform=XBOX").startsWith("HTTP/1.1 204"));
        QVERIFY(done.isEmpty());
        const auto page = ask("/?platform=EPIC&display_name=x%0d%0aSet-Cookie:%20a", true);
        QVERIFY(page.startsWith("HTTP/1.1 302"));
        QVERIFY(page.contains("Location: https://static-als.nvidia.com/result?platform=EPIC&ui_locales=en_US\r\n"));
        QVERIFY(!page.contains("Set-Cookie"));
        QCOMPARE(done.size(), 1);
        QCOMPARE(done[0][0].toBool(), true);
        QCOMPARE(ask("/?platform=EPIC"), "refused"); // closed again
    }
    // Whoever asked takes it down as soon as it hears, and the browser still goes on to NVIDIA's page.
    void answersBeforeItIsGone()
    {
        auto* s = new StoreSignIn(u"EPIC"_s);
        QVERIFY(s->listen({0}));
        connect(s, &StoreSignIn::done, s, &QObject::deleteLater);
        QTcpSocket c;
        c.connectToHost(QHostAddress::LocalHost, quint16(QUrl(s->address()).port()));
        QVERIFY(c.waitForConnected(1000));
        c.write("GET /?platform=EPIC HTTP/1.1\r\nHost: localhost\r\n\r\n");
        QTRY_COMPARE(c.state(), QAbstractSocket::UnconnectedState);
        QVERIFY(c.readAll().startsWith("HTTP/1.1 302"));
    }
    // A list that was cut off on its way is asked for once more; what is refused is not.
    void readsAgain()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QList<QByteArray> answers{"HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\n{\"a\":", "HTTP/1.1 200 OK\r\nContent-Length: 7\r\n\r\n{\"a\":1}",
                                  "HTTP/1.1 404 No\r\nContent-Length: 2\r\n\r\n{}"};
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto* s = server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [&, s] {
                s->readAll();
                s->write(answers.takeFirst());
                s->disconnectFromHost();
            });
        });
        const HttpRequest r{.url = u"http://127.0.0.1:%1/"_s.arg(server.serverPort())};
        QCOMPARE(QCoro::waitFor(http::read(r))["a"].integer(), 1);
        QCOMPARE(answers.size(), 1);
        QVERIFY_THROWS_EXCEPTION(ApiError, QCoro::waitFor(http::read(r)));
        QVERIFY(answers.isEmpty());
    }
    void givesUpOnTheBrowser()
    {
        StoreSignIn s(u"EPIC"_s, nullptr, std::chrono::milliseconds(50));
        QSignalSpy late(&s, &StoreSignIn::tooLate);
        QVERIFY(s.listen({0}));
        const auto port = QUrl(s.address()).port();
        QVERIFY(late.wait(1000));
        QTcpSocket c;
        c.connectToHost(QHostAddress::LocalHost, quint16(port));
        QVERIFY(!c.waitForConnected(500));
    }

    void adsOfASession()
    {
        const auto ads = QueueAds::from(json("{'sessionAdsRequired':true,'adProvider':0,'opportunity':{'queuePaused':true,'gracePeriodSeconds':30},'sessionAds':["
                                             "{'adId':'a','adState':5,'adLengthInSeconds':15},"
                                             "{'adId':'b','adState':1,'adLengthInSeconds':20.5,'adMediaFiles':[{'encodingProfile':'webm','mediaFileUrl':'https://ads.example/b.webm'},"
                                             "{'encodingProfile':'mp4deinterlaced720p','mediaFileUrl':'https://ads.example/b?x=1&y=2'}]},"
                                             "{'adId':'c','adState':0,'adMediaFiles':[{'encodingProfile':'mp4deinterlaced720p','mediaFileUrl':'file:///etc/hostname'}]},"
                                             "{'adState':1}]}"));
        QVERIFY(ads.required && ads.paused && !ads.browserOnly);
        QCOMPARE(ads.graceSeconds, 30);
        QCOMPARE(ads.list.size(), 3);
        QVERIFY(ads.list[0].over && !ads.list[1].over);
        QCOMPARE(ads.list[1].media, u"https://ads.example/b?x=1&y=2"_s);
        QCOMPARE(ads.list[1].seconds, 20.5);
        QVERIFY(ads.list[2].media.isEmpty()); // only from the network, and only encrypted
        QVERIFY(QueueAds::from(json("{'sessionProgress':{'isAdsRequired':true},'adProvider':1}")).browserOnly);
        QVERIFY(!QueueAds::from(json("{}")).required);
    }
    void adWatchedToTheEnd()
    {
        AdWatch w;
        w.offer({{u"a"_s, {}, 15, true}, {u"b"_s, {}, 15}, {u"c"_s, {}, 15}});
        QCOMPARE(w.next()->id, u"b"_s);
        QVERIFY(!w.finish({0, 100}) && !w.pause({0, 100}) && !w.resume({0, 100}));
        QVERIFY(w.start(u"b"_s, {1000, 100}));
        QVERIFY(!w.start(u"c"_s, {1000, 100})); // one at a time
        QVERIFY(!w.next());
        QVERIFY(w.pause({5000, 104}) && !w.pause({5000, 104}));
        QVERIFY(!w.finish({6000, 105})); // not while it stands still
        QVERIFY(w.resume({7000, 106}));
        QVERIFY(w.finish({18000, 117}));
        QCOMPARE(w.take(), (QList<AdUpdate>{{u"b"_s, AdUpdate::Start, 100, 0, 0}, {u"b"_s, AdUpdate::Pause, 104, 4000, 0}, {u"b"_s, AdUpdate::Resume, 106, 4000, 2000}, {u"b"_s, AdUpdate::Finish, 117, 15000, 2000}}));
        QVERIFY(!w.waiting());
        // Never twice, however long the service still lists it.
        QCOMPARE(w.next()->id, u"c"_s);
        QVERIFY(!w.start(u"b"_s, {19000, 118}) && !w.cancel(u"b"_s, {19000, 118}));
    }
    void adThatCannotBePlayed()
    {
        AdWatch w;
        w.offer({{u"a"_s, {}, 15}});
        QVERIFY(w.cancel(u"a"_s, {1000, 100}));
        QVERIFY(!w.next());
        auto lost = w.take();
        QCOMPARE(lost, (QList<AdUpdate>{{u"a"_s, AdUpdate::Cancel, 100, 0, 0}}));
        w.offer({{u"b"_s, {}, 15}});
        QVERIFY(w.start(u"b"_s, {2000, 101}));
        w.giveBack(lost);
        const auto body = adBody(w.take());
        QCOMPARE(body[u"action"_s].toInt(), 6);
        const auto list = body[u"adUpdates"_s].toArray();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].toObject()[u"adAction"_s].toInt(), 5);
        QCOMPARE(list[0].toObject()[u"watchedTimeInMs"_s].toInt(), 0);
        QCOMPARE(list[1].toObject(), (QJsonObject{{u"adId"_s, u"b"_s}, {u"adAction"_s, 1}, {u"clientTimestamp"_s, 101}, {u"watchedTimeInMs"_s, 0}, {u"pausedTimeInMs"_s, 0}}));
    }
};

} // namespace

QTEST_GUILESS_MAIN(AccountTest)
#include "account_test.moc"
