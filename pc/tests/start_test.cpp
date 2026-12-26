// Play, from the press to the pointer: the real Player and both engines, against pretend session
// services and the rigs of rig.cpp and webrig.cpp, which have to be built beside this one.
//
//   CLIP=clip.h264 start_test
//
// It shows what Kumori does with each kind of rig. Which kind NVIDIA's are, only a real one shows.

#include "app/AppModel.h"
#include "app/Player.h"
#include "pads/Pads.h"
#include "pretend.h"
#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace kumori;
using namespace Qt::StringLiterals;

namespace kumori {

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
        if (native && !m_kept.isEmpty()) env.insert(u"KEPT"_s, QString::fromUtf8(m_kept));
        p->setProcessEnvironment(env);
        const QString beside = QCoreApplication::applicationDirPath(), clip = qEnvironmentVariable("CLIP");
        if (native) p->start(beside + u"/rig"_s, {u"--serve"_s, clip, m_dir.path(), u"0"_s, u"0"_s});
        else p->start(beside + u"/webrig"_s, {u"--serve"_s, clip, m_dir.path()});
        p->waitForReadyRead(5000);
        const int port = p->readAllStandardOutput().split(' ').first().trimmed().toInt();
        if (native) m_place = {{u"usage"_s, 16}, {u"port"_s, port}, {u"ip"_s, u"127.0.0.1"_s}};
        else m_place = {{u"usage"_s, 14}, {u"port"_s, port}, {u"ip"_s, u"127.0.0.1"_s}, {u"resourcePath"_s, u"wss://127.0.0.1:%1/nvst"_s.arg(port)}};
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
        if (method == "POST" || method == "PUT") {
            const bool native = !body.contains("GSStreamerType");
            m_asked << QString::fromUtf8(method) + (native ? u" native"_s : u" web"_s);
            m_alive = true;
            makeRig(native);
        } else if (method != "GET") {
            m_asked << QString::fromUtf8(method);
        }
        const QJsonObject s{{u"sessionId"_s, u"s1"_s}, {u"status"_s, m_alive ? 3 : 0}, {u"connectionInfo"_s, QJsonArray{m_place}},
                            {u"iceServerConfiguration"_s, QJsonObject{{u"iceServers"_s, QJsonArray{QJsonObject{{u"urls"_s, u"stun:127.0.0.1:9"_s}}}}}}};
        Q_UNUSED(head)
        return QJsonDocument(QJsonObject{{u"requestStatus"_s, QJsonObject{{u"statusCode"_s, 1}}}, {u"session"_s, s}}).toJson(QJsonDocument::Compact);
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
                s->write("HTTP/1.1 200 X\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(out.size()) + "\r\n\r\n" + out);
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

    // As a real rig should be: nothing said about the pointer, and it comes by itself.
    void theRigNamesItsPointer()
    {
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        QVERIFY(wait([this] { return trace().contains(u"from the rig, start 0"_s); }, 4000));
        QTest::qWait(6000);
        QCOMPARE(m_asked, QStringList{u"POST native"_s}); // no second try
        QCOMPARE(settings->value("nativeStart").toStringList().value(1), u"0"_s);
        read(*m_rigs.back());
        QVERIFY(m_said.contains("channels 4555 before PLAY")); // all but the pointer's, and all before PLAY
        QVERIFY(!m_said.contains("pointer shapes"));
    }
    // An earlier Kumori left the rig's settings changed.
    void settingsLeftChanged()
    {
        m_kept = "1 1";
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"from the rig, start 0"_s); }, 15000));
    }
    void onlyOnTheChannel()
    {
        m_pointer = "channel";
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"from the rig, start 1"_s); }, 40000));
        QVERIFY(live());
        QCOMPARE(m_asked, (QStringList{u"POST native"_s, u"PUT native"_s}));
        // The next game begins with what worked.
        player->quit();
        QVERIFY(wait([this] { return player->settled(); }, 8000));
        m_asked.clear();
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"from the rig, start 1"_s); }, 15000));
        QCOMPARE(m_asked, QStringList{u"POST native"_s});
    }
    void onlyWhenAsked()
    {
        m_pointer = "asking";
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"from the rig, start 2"_s); }, 60000));
        QCOMPARE(m_asked, (QStringList{u"POST native"_s, u"PUT native"_s, u"PUT native"_s}));
    }
    // No native start brings it: the same game goes on over the browser route, now and next time.
    void neverOnNative()
    {
        m_pointer = "never";
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"only over web"_s); }, 80000));
        QVERIFY(live());
        QCOMPARE(m_asked, (QStringList{u"POST native"_s, u"PUT native"_s, u"PUT native"_s, u"PUT web"_s}));
        player->quit();
        QVERIFY(wait([this] { return player->settled(); }, 8000));
        m_asked.clear();
        player->play(game());
        QVERIFY(wait([this] { return live(); }, 15000));
        QCOMPARE(m_asked, QStringList{u"POST web"_s});
    }
    // Hidden everywhere is the game's own doing, and says nothing against native.
    void hiddenByTheGame()
    {
        m_pointer = "hidden";
        player->play(game());
        QVERIFY(wait([this] { return m_asked.contains(u"PUT web"_s) && live(); }, 80000));
        QTest::qWait(3000);
        QVERIFY(settings->value("pointerOnWeb").toStringList().isEmpty());
    }
    // One that was running already may well be in mouse-look, so nothing is tried on it.
    void goingBackToAGame()
    {
        m_pointer = "never";
        m_alive = true;
        makeRig(true);
        model->m_sessions = {ActiveSession{u"s1"_s, u"100"_s, 3, model->m_base, u"127.0.0.1:%1"_s.arg(m_cloud.serverPort())}};
        settings->keep("sessions", QVariantMap{{u"s1"_s, QVariantList{u"native"_s, 2560, 1440, 60, 0, u""_s}}});
        player->play(game());
        QVERIFY(wait([this] { return trace().contains(u"hidden, start 0"_s); }, 20000));
        QTest::qWait(3000);
        QVERIFY(live());
        QCOMPARE(m_asked, QStringList{u"PUT native"_s});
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
