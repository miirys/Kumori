#include "core/Secrets.h"

#include <QCoroSignal>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

#include <qt6keychain/keychain.h>

#include <chrono>

namespace kumori::secrets {

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

static const QString service = u"app.kumori.Kumori"_s;
static const QString key = u"sign-in"_s;

static QString fallbackPath() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/sign-in"_s; }

static void writeFallback(const QByteArray& value)
{
    const QString path = fallbackPath();
    if (value.isEmpty()) {
        QFile::remove(path);
        return;
    }
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(value);
    f.commit();
}

QCoro::Task<QByteArray> load()
{
    QFile f(fallbackPath());
    if (f.open(QIODevice::ReadOnly)) co_return f.readAll();
    auto* job = new QKeychain::ReadPasswordJob(service);
    job->setKey(key);
    job->setAutoDelete(false);
    job->start();
    // A locked keyring asks for its password, and the person may take their time.
    co_await qCoro(static_cast<QKeychain::Job*>(job), &QKeychain::Job::finished);
    const QByteArray value = job->error() == QKeychain::NoError ? job->binaryData() : QByteArray();
    job->deleteLater();
    co_return value;
}

QCoro::Task<void> save(QByteArray value)
{
    QKeychain::Job* job = nullptr;
    if (value.isEmpty()) {
        job = new QKeychain::DeletePasswordJob(service);
    } else {
        auto* write = new QKeychain::WritePasswordJob(service);
        write->setBinaryData(value);
        job = write;
    }
    job->setKey(key);
    job->setAutoDelete(false);
    job->start();
    co_await qCoro(job, &QKeychain::Job::finished);
    writeFallback(job->error() == QKeychain::NoError || value.isEmpty() ? QByteArray() : value);
    job->deleteLater();
}

} // namespace kumori::secrets
