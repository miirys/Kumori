#include "app/Discord.h"

#include "core/Http.h"

#include <QCoreApplication>
#include <QCoroFuture>
#include <QCoroNetworkReply>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QtConcurrentRun>
#include <QtEndian>

Q_LOGGING_CATEGORY(discordLog, "kumori.discord")

namespace kumori {

using namespace Qt::StringLiterals;

// ---- Which application is the game's ----

DiscordClues DiscordClues::of(const Game& g)
{
    static const QRegularExpression steam(u"steampowered\\.com/app/(\\d+)"_s);
    static const QRegularExpression xbox(u"(?:microsoft|xbox)\\.com/.*/([a-z0-9]{12})(?:[/?#]|$)"_s, QRegularExpression::CaseInsensitiveOption);
    DiscordClues c{g.title, {}, {}};
    for (const auto& v : g.variants) {
        if (const auto m = steam.match(v.url); m.hasMatch()) c.steam << m.captured(1);
        if (const auto m = xbox.match(v.url); m.hasMatch()) c.xbox << m.captured(1).toUpper();
    }
    return c;
}

static QString unmarked(QString title)
{
    static const QRegularExpression marks(u"[\u2122\u00AE\u00A9]"_s);
    return title.remove(marks);
}

// A title down to its letters and digits, as the two lists differ in everything else.
static QString plain(const QString& title)
{
    QString out;
    for (const QChar c : unmarked(title).replace(u'&', u"and"_s).normalized(QString::NormalizationForm_KD).toCaseFolded())
        if (c.isLetterOrNumber()) out += c;
    return out;
}

// GeForce NOW sometimes adds the store or the edition to a title. Discord has the game without it.
static QString withoutEdition(const QString& title)
{
    static const QRegularExpression edition(
        u"[\\s:,\u2013\u2014-]+(?:steam|epic games store|ubisoft connect|gog|xbox|ea app|origin|"
        "(?:(?:gold|deluxe|definitive|ultimate|complete|enhanced|standard|premium|legendary|anniversary|game of the year|goty)\\s*)+(?:edition)?)\\s*$"_s,
        QRegularExpression::CaseInsensitiveOption);
    return unmarked(title).remove(edition);
}

QString discordApplication(const QByteArray& list, const DiscordClues& clues)
{
    const QString title = plain(clues.title), shorter = plain(withoutEdition(clues.title));
    struct Found {
        QString id;
        bool sold; // Discord knows it from a store
    };
    QList<Found> named, shortNamed, alsoNamed;
    QString byXbox;
    const auto all = QJsonDocument::fromJson(list).array();
    for (const auto& entry : all) {
        const QJsonObject app = entry.toObject();
        const QString id = app.value(u"id"_s).toString();
        const QJsonArray skus = app.value(u"third_party_skus"_s).toArray();
        bool otherSteam = false;
        for (const auto& s : skus) {
            const QJsonObject sku = s.toObject();
            const QString store = sku.value(u"distributor"_s).toString(), number = sku.value(u"id"_s).toString();
            if (store == u"steam") {
                if (clues.steam.contains(number)) return id;
                otherSteam = !clues.steam.isEmpty();
            } else if ((store == u"xbox" || store == u"microsoft") && clues.xbox.contains(number)) {
                byXbox = id;
            }
        }
        // The same title under another number on Steam is another game, such as a remake.
        if (otherSteam || id.isEmpty()) continue;
        const Found it{id, !skus.isEmpty()};
        const QString name = plain(app.value(u"name"_s).toString());
        if (name == title) named << it;
        else if (name == shorter) shortNamed << it;
        for (const auto& a : app.value(u"aliases"_s).toArray()) {
            if (plain(a.toString()) != title) continue;
            alsoNamed << it;
            break;
        }
    }
    if (!byXbox.isEmpty()) return byXbox;
    if (title.isEmpty()) return {};
    // Of several with one name, it is the one that is sold somewhere. When that does not settle it,
    // none is shown rather than a wrong one.
    for (auto* some : {&named, &shortNamed, &alsoNamed}) {
        if (some->isEmpty()) continue;
        if (some->size() > 1) some->removeIf([](const Found& f) { return !f.sold; });
        return some->size() == 1 ? some->first().id : QString();
    }
    return {};
}

// ---- Speaking to Discord ----

namespace {
enum Kind : quint32 { Hello, Frame, Bye, Ping, Pong };
constexpr int Header = 8;
constexpr int AgainMs = 15000;

QByteArray compact(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

// Where Discord listens: with the session's other sockets, or in a folder of its own when it comes
// from Flatpak or Snap. A second Discord takes the next number.
QStringList usualPlaces()
{
    QStringList out;
#ifdef Q_OS_WIN
    for (int i = 0; i < 10; ++i) out << u"discord-ipc-%1"_s.arg(i);
#else
    QStringList folders;
    const QString session = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!session.isEmpty()) {
        folders << session;
        for (const auto& app : {u"com.discordapp.Discord"_s, u"com.discordapp.DiscordCanary"_s, u"dev.vencord.Vesktop"_s}) folders << session + u"/app/"_s + app;
        folders << session + u"/.flatpak/dev.vencord.Vesktop/xdg-run"_s << session + u"/snap.discord"_s;
    }
    folders << QDir::tempPath();
    for (const auto& f : folders) for (int i = 0; i < 10; ++i) out << f + u"/discord-ipc-%1"_s.arg(i);
#endif
    return out;
}
} // namespace

DiscordPresence::DiscordPresence(Settings* settings, QObject* parent)
    : QObject(parent), list(u"https://discord.com/api/v10/applications/detectable"_s), places(usualPlaces()), m_settings(settings)
{
    m_again.setSingleShot(true);
    m_again.setInterval(AgainMs);
    connect(&m_again, &QTimer::timeout, this, &DiscordPresence::work);
    m_patience.setSingleShot(true);
    m_patience.setInterval(5000);
    connect(&m_patience, &QTimer::timeout, this, &DiscordPresence::failed);
    connect(&m_socket, &QLocalSocket::readyRead, this, &DiscordPresence::read);
    connect(&m_socket, &QLocalSocket::disconnected, this, &DiscordPresence::failed);
}

void DiscordPresence::play(const Game& g, const QDateTime& since)
{
    if (m_since == since && m_game.id == g.id) return;
    stop();
    m_game = g;
    m_since = since;
    work();
}

void DiscordPresence::stop()
{
    ++m_run;
    m_again.stop();
    close(); // Discord takes the game down with the connection
    m_game = {};
    m_since = {};
    m_application.clear();
}

void DiscordPresence::work()
{
    if (m_application.isEmpty()) look(m_run);
    else open();
}

// The answer is kept for each game, so the list is only fetched for one that is new here.
QCoro::Task<void> DiscordPresence::look(int run)
{
    const QPointer<DiscordPresence> self = this;
    const QByteArray key = "discord/" + m_game.id.toUtf8();
    const QVariantList kept = m_settings->value(key.constData()).toList();
    QString id = kept.value(0).toString();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (kept.isEmpty() || now - kept.value(1).toLongLong() > (id.isEmpty() ? 3 : 30) * 86400ll) {
        QNetworkRequest r(list);
        r.setTransferTimeout(30000);
        const std::unique_ptr<QNetworkReply> reply(http::manager()->get(r));
        co_await reply.get();
        if (!self || run != m_run) co_return;
        if (reply->error() == QNetworkReply::NoError) {
            // It is long, so it is read away from the interface.
            id = co_await QtConcurrent::run(discordApplication, reply->readAll(), DiscordClues::of(m_game));
            if (!self || run != m_run) co_return;
            m_settings->keep(key.constData(), QVariantList{id, now});
        } else if (id.isEmpty()) {
            qCInfo(discordLog) << "no list of games";
            m_again.start();
            co_return;
        }
    }
    if (id.isEmpty()) {
        qCInfo(discordLog) << "Discord has no application for this game";
        co_return;
    }
    m_application = id;
    open();
}

void DiscordPresence::open()
{
    for (; m_place < places.size(); ++m_place) {
        const QString& place = places[m_place];
#ifndef Q_OS_WIN
        if (!QFile::exists(place)) continue;
#endif
        m_socket.connectToServer(place);
        if (!m_socket.waitForConnected(200)) {
            m_socket.abort();
            continue;
        }
        m_patience.start();
        send(Hello, compact({{u"v"_s, 1}, {u"client_id"_s, m_application}}));
        return;
    }
    // Discord may be started later.
    m_place = 0;
    m_again.start();
}

void DiscordPresence::close()
{
    m_patience.stop();
    const QSignalBlocker quiet(m_socket);
    m_socket.abort();
    m_in.clear();
    m_place = 0;
    m_shown = false;
}

// This one hung up or never answered. Another may be listening further on.
void DiscordPresence::failed()
{
    const int next = m_shown ? 0 : m_place + 1;
    close();
    m_place = next;
    if (next == 0 || next >= places.size()) m_again.start();
    else open();
}

void DiscordPresence::send(quint32 kind, const QByteArray& body)
{
    QByteArray out(Header, Qt::Uninitialized);
    qToLittleEndian(kind, out.data());
    qToLittleEndian(quint32(body.size()), out.data() + 4);
    m_socket.write(out + body);
}

void DiscordPresence::read()
{
    m_in += m_socket.readAll();
    while (m_in.size() >= Header) {
        const auto kind = qFromLittleEndian<quint32>(m_in.constData());
        const auto size = qFromLittleEndian<quint32>(m_in.constData() + 4);
        if (size > 1 << 20) return failed();
        if (m_in.size() - Header < qsizetype(size)) return;
        const QByteArray body = m_in.mid(Header, size);
        m_in.remove(0, Header + size);
        if (kind == Ping) send(Pong, body);
        if (kind == Bye) {
            qCInfo(discordLog) << "refused" << J::parse(body)["code"].integer().value_or(0);
            return failed();
        }
        if (kind != Frame) continue;
        // The rest of an answer is about the player's Discord account and is left alone.
        const J answer = J::parse(body);
        const QString event = answer["evt"].string();
        if (event == u"READY") {
            m_patience.stop();
            m_shown = true;
            send(Frame, compact({{u"cmd"_s, u"SET_ACTIVITY"_s}, {u"nonce"_s, u"1"_s},
                                 {u"args"_s, QJsonObject{{u"pid"_s, QCoreApplication::applicationPid()},
                                                         {u"activity"_s, QJsonObject{{u"timestamps"_s, QJsonObject{{u"start"_s, m_since.toMSecsSinceEpoch()}}}}}}}}));
        } else if (event == u"ERROR") {
            qCInfo(discordLog) << "not shown" << answer["data"]["code"].integer().value_or(0);
        } else if (answer["cmd"].string() == u"SET_ACTIVITY") {
            qCInfo(discordLog) << "shown";
        }
    }
}

} // namespace kumori
