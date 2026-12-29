#include "core/Secrets.h"

#include <QCoroSignal>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dpapi.h>
#else
#include <qt6keychain/keychain.h>
#endif

#include <chrono>

namespace kumori::secrets {

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

#ifndef Q_OS_WIN
static const QString service = u"app.kumori.KumoriPreview"_s;
static const QString key = u"sign-in"_s;
#endif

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

#ifdef Q_OS_WIN

// Windows' own password store takes no more than 2.5 KB, and a sign-in is longer. It is kept in a
// file instead, encrypted by Windows so that only this account on this computer can read it.
static QByteArray seal(const QByteArray& value, bool open)
{
    DATA_BLOB in{DWORD(value.size()), reinterpret_cast<BYTE*>(const_cast<char*>(value.constData()))}, out{};
    const BOOL done = open ? CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
                           : CryptProtectData(&in, L"Kumori", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (!done) return {};
    const QByteArray result(reinterpret_cast<const char*>(out.pbData), qsizetype(out.cbData));
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return result;
}

QCoro::Task<QByteArray> load()
{
    QFile f(fallbackPath());
    co_return f.open(QIODevice::ReadOnly) ? seal(f.readAll(), true) : QByteArray();
}

QCoro::Task<void> save(QByteArray value)
{
    writeFallback(value.isEmpty() ? value : seal(value, false));
    co_return;
}

#else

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

#endif

} // namespace kumori::secrets
