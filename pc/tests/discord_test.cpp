// Showing the game on Discord, against a pretend Discord on this computer. It shows which
// application Kumori picks for a game and what it says, and nothing about Discord's own app.
// DISCORD_LIST=file runs the picking against a copy of the real list as well.

#include "app/Discord.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <QtEndian>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace {

const QByteArray List = R"([
  {"id":"1","name":"Tidebreaker","aliases":["Lanternfall"],"third_party_skus":[{"distributor":"steam","id":"100"}]},
  {"id":"2","name":"Lanternfall","aliases":[],"third_party_skus":[{"distributor":"steam","id":"200"},{"distributor":"xbox","id":"9N7TFFRRZCC9"}]},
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

QByteArray frame(quint32 kind, const QByteArray& body)
{
    QByteArray out(8, Qt::Uninitialized);
    qToLittleEndian(kind, out.data());
    qToLittleEndian(quint32(body.size()), out.data() + 4);
    return out + body;
}

// Answers as Discord does and keeps what it was told.
struct Pretend {
    QLocalServer server;
    QList<QJsonObject> hellos, told;
    QPointer<QLocalSocket> peer;
    int pongs = 0;
    bool refuses = false;

    explicit Pretend(const QString& at)
    {
        server.listen(at);
        QObject::connect(&server, &QLocalServer::newConnection, &server, [this] {
            peer = server.nextPendingConnection();
            QObject::connect(peer, &QLocalSocket::readyRead, peer, [this, s = peer.data(), in = QByteArray()]() mutable {
                in += s->readAll();
                while (in.size() >= 8) {
                    const auto kind = qFromLittleEndian<quint32>(in.constData());
                    const auto size = qsizetype(qFromLittleEndian<quint32>(in.constData() + 4));
                    if (in.size() < 8 + size) return;
                    const auto body = QJsonDocument::fromJson(in.mid(8, size)).object();
                    in.remove(0, 8 + size);
                    if (kind == 0) {
                        hellos << body;
                        if (refuses) {
                            s->write(frame(2, R"({"code":4000})"));
                            continue;
                        }
                        // In two pieces, with a ping behind it.
                        const QByteArray ready = frame(1, R"({"cmd":"DISPATCH","evt":"READY","data":{}})") + frame(3, "{}");
                        s->write(ready.left(11));
                        s->flush();
                        QTimer::singleShot(20, s, [s, ready] { s->write(ready.mid(11)); });
                    } else if (kind == 1) {
                        told << body;
                        s->write(frame(1, R"({"cmd":"SET_ACTIVITY","evt":null,"data":{}})"));
                    } else if (kind == 4) {
                        ++pongs;
                    }
                }
            });
        });
    }
};

} // namespace

class DiscordTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_folder;

    QString place(const QString& name) const
    {
#ifdef Q_OS_WIN
        return u"kumori-test-"_s + name + QUuid::createUuid().toString(QUuid::Id128);
#else
        return m_folder.filePath(name);
#endif
    }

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

    void showsTheGame()
    {
        const QString at = place(u"a"_s);
        Pretend discord(at);
        Settings settings;
        DiscordPresence p(&settings);
        p.list = QUrl::fromLocalFile(m_folder.filePath(u"list.json"_s));
        p.places = {place(u"nobody"_s), at};
        const auto since = QDateTime::currentDateTimeUtc();
        p.play(game("Lanternfall"), since);
        QTRY_COMPARE(discord.told.size(), 1);
        QCOMPARE(discord.hellos.size(), 1);
        QCOMPARE(discord.hellos[0].value(u"client_id"_s).toString(), u"2"_s);
        QCOMPARE(discord.hellos[0].value(u"v"_s).toInt(), 1);
        const QJsonObject args = discord.told[0].value(u"args"_s).toObject();
        QCOMPARE(args.value(u"pid"_s).toInteger(), QCoreApplication::applicationPid());
        // Only the time. Discord fills in the name and the picture from the application.
        QCOMPARE(args.value(u"activity"_s).toObject(), (QJsonObject{{u"timestamps"_s, QJsonObject{{u"start"_s, since.toMSecsSinceEpoch()}}}}));
        QTRY_COMPARE(discord.pongs, 1);

        p.play(game("Lanternfall"), since); // said again at every change of the player's
        QTest::qWait(100);
        QCOMPARE(discord.told.size(), 1);

        // The next game speaks as itself, on a connection of its own.
        p.play(game("Tidebreaker"), since.addSecs(60));
        QTRY_COMPARE(discord.told.size(), 2);
        QCOMPARE(discord.hellos[1].value(u"client_id"_s).toString(), u"1"_s);

        p.stop();
        QTRY_VERIFY(!discord.peer || discord.peer->state() == QLocalSocket::UnconnectedState);
    }

    // The answer is kept, so a game played before needs no list.
    void remembers()
    {
        const QString at = place(u"b"_s);
        Pretend discord(at);
        Settings settings;
        DiscordPresence p(&settings);
        p.list = QUrl::fromLocalFile(m_folder.filePath(u"gone.json"_s));
        p.places = {at};
        p.play(game("Lanternfall"), QDateTime::currentDateTimeUtc());
        QTRY_COMPARE(discord.told.size(), 1);
    }

    void saysNothingForAnUnknownGame()
    {
        const QString at = place(u"c"_s);
        Pretend discord(at);
        Settings settings;
        DiscordPresence p(&settings);
        p.list = QUrl::fromLocalFile(m_folder.filePath(u"list.json"_s));
        p.places = {at};
        p.play(game("Pollen"), QDateTime::currentDateTimeUtc());
        QTRY_VERIFY(!settings.value("discord/Pollen").toList().isEmpty());
        QTest::qWait(100);
        QVERIFY(discord.hellos.isEmpty());
    }

    void goesOnToTheNextDiscord()
    {
        const QString one = place(u"d"_s), two = place(u"e"_s);
        Pretend first(one), second(two);
        first.refuses = true;
        Settings settings;
        DiscordPresence p(&settings);
        p.list = QUrl::fromLocalFile(m_folder.filePath(u"list.json"_s));
        p.places = {one, two};
        p.play(game("Lanternfall"), QDateTime::currentDateTimeUtc());
        QTRY_COMPARE(second.told.size(), 1);
        QVERIFY(first.told.isEmpty());
    }
};

QTEST_GUILESS_MAIN(DiscordTest)
#include "discord_test.moc"
