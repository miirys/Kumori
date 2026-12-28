// What NVIDIA says about an account, and what Kumori makes of it. Nothing here asks NVIDIA.

#include "gfn/Ads.h"
#include "gfn/Plan.h"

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
