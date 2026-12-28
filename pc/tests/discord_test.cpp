// DISCORD_LIST=file also checks a copy of the public game directory.
#include "app/Discord.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace {

const QByteArray List = R"([
  {"id":"1","executables":[{"os":"win32","name":"tide.exe"}],"name":"Tidebreaker","aliases":["Lanternfall"],"third_party_skus":[{"distributor":"steam","id":"100"}]},
  {"id":"2","executables":[{"os":"win32","name":"lantern/bin/test game.exe"}],"name":"Lanternfall","aliases":[],"third_party_skus":[{"distributor":"steam","id":"200"},{"distributor":"xbox","id":"9N7TFFRRZCC9"}]},
  {"id":"3","name":"Ember Garden: Gold","aliases":["Ember"],"third_party_skus":[]},
  {"id":"4","name":"Copperline","aliases":[],"third_party_skus":[]},
  {"id":"5","name":"COPPERLINE","aliases":[],"third_party_skus":[{"distributor":"epic","id":"x"}]},
  {"id":"6","name":"Starling","aliases":[],"third_party_skus":[]},
  {"id":"7","name":"Starling","aliases":[],"third_party_skus":[]},
  {"id":"8","name":"Moth and Key","aliases":[],"third_party_skus":[]}
])";

Game game(const char* title, const char* store = "", const char* url = "")
{
    Game g;
    g.id = QString::fromUtf8(title);
    g.title = g.id;
    Variant v;
    v.store = QString::fromLatin1(store);
    v.url = QString::fromLatin1(url);
    g.variants = {v};
    return g;
}

} // namespace

class DiscordTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_folder;

private slots:
    void initTestCase()
    {
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_folder.path());
        QFile f(m_folder.filePath(u"list.json"_s));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(List);
    }

    void picks_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("id");
        QTest::newRow("by its number on Steam, whatever it is called") << u"Tide Breaker II"_s << u"https://store.steampowered.com/app/100/Tidebreaker/"_s << u"1"_s;
        QTest::newRow("by its number on Xbox") << u"Lantern"_s << u"https://www.xbox.com/en-US/games/store/lantern/9n7tffrrzcc9/0010"_s << u"2"_s;
        QTest::newRow("a name before another game's second name") << u"Lanternfall\u2122"_s << u""_s << u"2"_s;
        QTest::newRow("another game on Steam with the same name") << u"Lanternfall"_s << u"https://store.steampowered.com/app/999"_s << u""_s;
        QTest::newRow("a second name") << u"Ember"_s << u""_s << u"3"_s;
        QTest::newRow("the edition when it has its own") << u"Ember Garden\u00AE: Gold"_s << u""_s << u"3"_s;
        QTest::newRow("without the edition") << u"Moth & Key - Game of the Year Edition"_s << u""_s << u"8"_s;
        QTest::newRow("without the store") << u"Moth & Key - Epic Games Store"_s << u""_s << u"8"_s;
        QTest::newRow("the one that is sold") << u"Copperline"_s << u""_s << u"5"_s;
        QTest::newRow("two that can't be told apart") << u"Starling"_s << u""_s << u""_s;
        QTest::newRow("a part of a name") << u"Moth"_s << u""_s << u""_s;
        QTest::newRow("no letters") << u"\u2122"_s << u""_s << u""_s;
    }
    void picks()
    {
        QFETCH(QString, title);
        QFETCH(QString, url);
        QTEST(discordApplication(List, DiscordClues::of(game(title.toUtf8().constData(), "", url.toLatin1().constData()))), "id");
    }

    void picksFromTheRealList()
    {
        QFile f(qEnvironmentVariable("DISCORD_LIST"));
        if (f.fileName().isEmpty()) QSKIP("DISCORD_LIST is not set");
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray list = f.readAll();
        const auto id = [&](const Game& g) { return discordApplication(list, DiscordClues::of(g)); };
        QCOMPARE(id(game("Wuthering Waves")), u"1247227126416146462"_s);
        QCOMPARE(id(game("Cyberpunk 2077", "STEAM", "https://store.steampowered.com/app/1091500")), u"787443973538971748"_s);
        QCOMPARE(id(game("Honkai: Star Rail")), u"1121201675240210523"_s);
        QCOMPARE(id(game("Zenless Zone Zero")), u"1257819671114289184"_s);
        QCOMPARE(id(game("Fortnite\u00AE")), u"1402418703554842694"_s);
    }

    void executable()
    {
        const auto entries = QJsonDocument::fromJson(R"([
          {"os":"win32","name":"game.exe"},
          {"os":"win32","name":"app/bin/game.exe"},
          {"os":"win32","name":"app/bin/longer/launcher.exe","is_launcher":true},
          {"os":"darwin","name":"app/bin/longer/not-windows.exe"}
        ])").array();
        QCOMPARE(discordExecutable(entries), u"app/bin/game.exe"_s);
        for (const auto name : {"../escape.exe", "bin/../escape.exe", "x/./app.exe", "/app.exe", "c:/bin/app.exe",
                                "bin\\app.exe", "aux.exe", "x//app.exe", "bad.exe:stream", "a.bat"}) {
            QVERIFY(discordExecutable({QJsonObject{{u"os"_s, u"win32"_s}, {u"name"_s, QString::fromLatin1(name)}}}).isEmpty());
        }
    }

    void followsTheStream()
    {
        Settings settings;
        DiscordPresence p(&settings);
        auto* helper = p.findChild<QProcess*>();
        QVERIFY(helper);
        const auto since = QDateTime::currentDateTimeUtc();
        p.list = QUrl::fromLocalFile(m_folder.filePath(u"list.json"_s));
        p.play(game("Lanternfall"), since);
        QTRY_COMPARE(helper->state(), QProcess::Running);
        const QString first = helper->program();
        QVERIFY(first.endsWith(u"/lantern/bin/test game.exe"));
        const auto pid = helper->processId();
        p.play(game("Lanternfall"), since);
        QCOMPARE(helper->processId(), pid);
        p.play(game("Tidebreaker"), since.addSecs(60));
        QTRY_COMPARE(helper->state(), QProcess::Running);
        QVERIFY(helper->program().endsWith(u"/tide.exe"));
        QVERIFY(!QFile::exists(first));
        p.stop();
        QCOMPARE(helper->state(), QProcess::NotRunning);
        QVERIFY(!QFile::exists(helper->program()));

        p.list = QUrl::fromLocalFile(m_folder.filePath(u"gone.json"_s));
        p.play(game("Lanternfall"), since);
        QTRY_COMPARE(helper->state(), QProcess::Running);
        p.stop();
    }

    void noMatch()
    {
        Settings settings;
        DiscordPresence p(&settings);
        p.list = QUrl::fromLocalFile(m_folder.filePath(u"list.json"_s));
        p.play(game("Pollen"), QDateTime::currentDateTimeUtc());
        QTRY_VERIFY(!settings.value("discordPath/Pollen").toList().isEmpty());
        QCOMPARE(p.findChild<QProcess*>()->state(), QProcess::NotRunning);
    }
};

QTEST_GUILESS_MAIN(DiscordTest)
#include "discord_test.moc"
