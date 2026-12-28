// What NVIDIA says about an account, and what Kumori makes of it. Nothing here asks NVIDIA.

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
};

} // namespace

QTEST_GUILESS_MAIN(AccountTest)
#include "account_test.moc"
