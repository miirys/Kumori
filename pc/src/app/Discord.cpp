#include "app/Discord.h"

#include "core/Http.h"

#include <QCoreApplication>
#include <QCoroFuture>
#include <QCoroNetworkReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QtConcurrentRun>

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

static QString matchingId(const QJsonArray& all, const DiscordClues& clues)
{
    const QString title = plain(clues.title), shorter = plain(withoutEdition(clues.title));
    struct Found {
        QString id;
        bool sold; // Discord knows it from a store
    };
    QList<Found> named, shortNamed, alsoNamed;
    QString byXbox;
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

QString discordApplication(const QByteArray& list, const DiscordClues& clues)
{
    return matchingId(QJsonDocument::fromJson(list).array(), clues);
}

// Names come from the network or the settings. Only allow a relative game path inside
// the private folder. The program itself always comes from the Kumori installation.
static bool safeName(const QString& name)
{
    static const QRegularExpression part(u"^[a-z0-9_()+-][a-z0-9_. ()+-]*$"_s, QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression reserved(u"^(con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\\.|$)"_s, QRegularExpression::CaseInsensitiveOption);
    if (name.size() > 180 || !name.endsWith(u".exe", Qt::CaseInsensitive)) return false;
    for (const auto& s : name.split(u'/')) {
        if (!part.match(s).hasMatch() || s.contains(u'\n') || s.endsWith(u'.') || s.endsWith(u' ') || reserved.match(s).hasMatch()) return false;
    }
    return true;
}

QString discordExecutable(const QJsonArray& executables)
{
    QString best;
    for (const auto& entry : executables) {
        const auto exe = entry.toObject();
        if (exe.value(u"os"_s).toString() != u"win32" || exe.value(u"is_launcher"_s).toBool()) continue;
        const QString name = exe.value(u"name"_s).toString();
        if (!safeName(name)) continue;
        // A shared engine may give many games the same file name. Prefer the full path.
        if (name.count(u'/') > best.count(u'/') || (name.count(u'/') == best.count(u'/') && name.size() > best.size())) best = name;
    }
    return best;
}

static QString gamePath(const QByteArray& list, const DiscordClues& clues)
{
    const auto apps = QJsonDocument::fromJson(list).array();
    const auto id = matchingId(apps, clues);
    if (id.isEmpty()) return {};
    for (const auto& entry : apps) {
        const auto app = entry.toObject();
        if (app.value(u"id"_s).toString() == id) return discordExecutable(app.value(u"executables"_s).toArray());
    }
    return {};
}

DiscordPresence::DiscordPresence(Settings* settings, QObject* parent)
    : QObject(parent), list(u"https://discord.com/api/v10/applications/detectable"_s), m_settings(settings)
{
    m_again.setSingleShot(true);
    m_again.setInterval(15000);
    connect(&m_again, &QTimer::timeout, this, [this] { look(m_run); });
    connect(&m_helper, &QProcess::errorOccurred, this, [](QProcess::ProcessError error) {
        qCInfo(discordLog) << "presence helper error" << int(error);
    });
}

void DiscordPresence::play(const Game& g, const QDateTime& since)
{
    if (m_since == since && m_game.id == g.id) return;
    stop();
    if (!since.isValid() || g.id.isEmpty()) return;
    m_game = g;
    m_since = since;
    look(m_run);
}

void DiscordPresence::stop()
{
    ++m_run;
    m_again.stop();
    if (m_helper.state() != QProcess::NotRunning) {
        m_helper.closeWriteChannel();
        if (!m_helper.waitForFinished(250) && m_helper.state() != QProcess::NotRunning) {
            m_helper.kill();
            m_helper.waitForFinished(250);
        }
    }
    m_folder.reset();
    m_game = {};
    m_since = {};
}

QCoro::Task<void> DiscordPresence::look(int run)
{
    const QPointer<DiscordPresence> self = this;
    const QByteArray key = "discordPath/" + m_game.id.toUtf8();
    const QVariantList kept = m_settings->value(key.constData()).toList();
    QString name = kept.value(0).toString();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (kept.isEmpty() || now - kept.value(1).toLongLong() > (name.isEmpty() ? 3 : 30) * 86400ll) {
        QNetworkRequest r(list);
        r.setTransferTimeout(30000);
        const std::unique_ptr<QNetworkReply> reply(http::manager()->get(r));
        co_await reply.get();
        if (!self || run != m_run) co_return;
        if (reply->error() == QNetworkReply::NoError) {
            name = co_await QtConcurrent::run(gamePath, reply->readAll(), DiscordClues::of(m_game));
            if (!self || run != m_run) co_return;
            m_settings->keep(key.constData(), QVariantList{name, now});
        } else if (name.isEmpty()) {
            qCInfo(discordLog) << "no list of games";
            m_again.start();
            co_return;
        }
    }
    if (!name.isEmpty()) start(name);
}

void DiscordPresence::start(const QString& name)
{
    if (!safeName(name)) return;
    QString source = QCoreApplication::applicationDirPath() + u"/kumori-presence"_s;
#ifdef Q_OS_WIN
    source += u".exe"_s;
#endif
    m_folder = std::make_unique<QTemporaryDir>(QDir::tempPath() + u"/kumori-presence-XXXXXX"_s);
    if (!m_folder->isValid()) return;
    const auto path = m_folder->filePath(name);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !QFile::copy(source, path)) {
        qCInfo(discordLog) << "could not prepare presence helper";
        return;
    }
    m_helper.start(path);
}

} // namespace kumori
