#include "ui/Portrait.h"

#include "ui/Shell.h"
#include "ui/Spring.h"

#include <QColorSpace>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFuture>
#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QWindow>
#include <QtConcurrentRun>

#ifdef Q_OS_LINUX
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QUuid>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#endif

#include <algorithm>
#include <cmath>

namespace kumori {

using namespace Qt::StringLiterals;

namespace {

constexpr int Side = 512, Whole = 2048;
// Pictures made of pixels. An SVG can ask for other files.
constexpr std::array Formats{"jpeg", "jpg", "png", "webp", "gif", "bmp", "avif", "heif", "heic", "jxl", "tiff"};

QDir folder() { return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)); }

bool saved(const QImage& image, const QString& to, const char* format, int quality)
{
    if (!folder().mkpath(u"."_s)) return false;
    QSaveFile file(to);
    return file.open(QIODevice::WriteOnly) && image.save(&file, format, quality) && file.commit();
}

// The chosen picture as a file of its own with nothing in it but the picture: no place, no camera.
// Gives its name, or nothing if it can't be used.
QString copied(const QString& from, const QString& to)
{
    if (const QFileInfo info(from); !info.isFile() || info.size() > 100ll * 1024 * 1024) return {};
    QImageReader reader(from);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true); // a phone writes down which way up it was held
    const QByteArray format = reader.format();
    if (std::ranges::none_of(Formats, [&](const char* f) { return format == f; })) return {};
    // Read no larger than needed. Qt itself refuses what takes more than 256 MB on the way.
    const QSize size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 120'000'000) return {};
    if (std::max(size.width(), size.height()) > Whole) reader.setScaledSize(size.scaled(Whole, Whole, Qt::KeepAspectRatio).expandedTo({1, 1}));
    QImage read = reader.read();
    if (read.isNull()) return {};
    if (read.colorSpace().isValid()) read.convertToColorSpace(QColorSpace::SRgb);
    const bool clear = read.hasAlphaChannel();
    QImage out(read.size(), clear ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    out.fill(Qt::transparent);
    QPainter(&out).drawImage(0, 0, read);
    const QString name = to + (clear ? u".png"_s : u".jpg"_s);
    return saved(out, name, clear ? "PNG" : "JPG", clear ? 85 : 95) ? name : QString();
}

// Cuts `part` out of the whole picture. The small one remembers where it came from. One from before
// there was a whole one is kept as such from now on, under `keep`. Gives the whole one's name.
QString cutOut(const QString& whole, const QRectF& part, const QString& keep, const QString& to)
{
    const QImage from(whole);
    if (from.isNull()) return {};
    QString own = whole;
    if (QFileInfo(whole).fileName().startsWith(u"picture-")) {
        own = keep + u".png"_s;
        if (!QFile::copy(whole, own)) return {};
    }
    const int most = std::min(from.width(), from.height()), side = std::clamp(int(std::lround(part.width() * from.width())), 1, most);
    const int x = std::clamp(int(std::lround(part.x() * from.width())), 0, from.width() - side), y = std::clamp(int(std::lround(part.y() * from.height())), 0, from.height() - side);
    QImage out = from.copy(x, y, side, side);
    if (side > Side) out = out.scaled(Side, Side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    out.setText(u"original"_s, QFileInfo(own).fileName());
    out.setText(u"cut"_s, u"%1 %2 %3 %4"_s.arg(part.x()).arg(part.y()).arg(part.width()).arg(part.height()));
    return saved(out, to, "PNG", -1) ? own : QString();
}

QStringList kept(const QStringList& names)
{
    QStringList out;
    for (const QString& name : names) {
        // The newest first: their names end in the time.
        for (const QString& f : folder().entryList({u"picture-"_s + name + u"*.png"_s}, QDir::Files, QDir::Name | QDir::Reversed)) out << folder().filePath(f);
    }
    return out;
}

void clear(const QStringList& names, const QStringList& except = {})
{
    for (const QString& name : names)
        for (const QString& f : folder().entryList({u"picture-"_s + name + u'*', u"original-"_s + name + u'*'}, QDir::Files))
            if (const QString path = folder().filePath(f); !except.contains(path)) QFile::remove(path);
}

// A new name each time, so that nothing goes on showing the one before.
QString fresh(const QString& kind, const QString& name) { return folder().filePath(kind + name + QString::number(QDateTime::currentMSecsSinceEpoch())); }

} // namespace

Portrait::Portrait(QObject* parent) : QObject(parent)
{
    m_calm.setSingleShot(true);
    m_calm.setInterval(6000);
    connect(&m_calm, &QTimer::timeout, this, [this] { say({}); });
    // It may be on show nowhere just now, and then nobody says when it is ready.
    m_late.setSingleShot(true);
    m_late.setInterval(1500);
    connect(&m_late, &QTimer::timeout, this, &Portrait::cross);
    m_fade.setEasingCurve(QEasingCurve::InOutQuad);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { m_across = v.toDouble(); emit acrossChanged(); });
    connect(&m_fade, &QVariantAnimation::finished, this, [this] {
        m_places[std::size_t(1 - m_front)].clear();
        emit placesChanged();
        begin(); // to what was chosen in the meantime
    });
    connect(Shell::instance()->model(), &AppModel::accountChanged, this, &Portrait::look);
    look();
}

// Whose picture it is.
void Portrait::look()
{
    const auto* model = Shell::instance()->model();
    QStringList names;
    for (const QString& who : {model->email(), model->userName()})
        if (!who.isEmpty()) names << QString::fromLatin1(QCryptographicHash::hash(who.toUtf8(), QCryptographicHash::Sha256).toHex().first(12)) + u'-';
    if (names.isEmpty()) { m_away = true; return; } // signed out, and nowhere to be seen
    if (names == m_names && !m_away) return;
    leave();
    setBusy(false);
    ++m_run;
    m_names = names;
    show(kept(names).value(0), m_away);
    m_away = false;
}

void Portrait::say(const QString& problem)
{
    if (problem.isEmpty()) m_calm.stop();
    else m_calm.start();
    if (m_problem == problem) return;
    m_problem = problem;
    emit problemChanged();
}

void Portrait::show(const QString& file, bool atOnce)
{
    m_file = file;
    emit chosenChanged();
    if (atOnce) {
        m_fade.stop();
        m_late.stop();
        m_waiting = false;
        m_across = m_front;
        m_places[std::size_t(m_front)] = file;
        m_places[std::size_t(1 - m_front)].clear();
        emit placesChanged();
        emit acrossChanged();
    } else if (m_fade.state() != QAbstractAnimation::Running) begin();
}

// The new one goes where nothing is seen of it, and the old one stays until it can be drawn.
void Portrait::begin()
{
    auto& back = m_places[std::size_t(1 - m_front)];
    m_waiting = false;
    m_late.stop();
    if (m_places[std::size_t(m_front)] == m_file) {
        if (back.isEmpty()) return;
        back.clear();
        emit placesChanged();
        return;
    }
    m_waiting = true;
    back = m_file;
    emit placesChanged();
    if (m_file.isEmpty()) cross();
    else if (m_waiting) m_late.start(); // one that is known already may have said so by now
}

void Portrait::decoded(const QUrl& picture)
{
    if (m_waiting && !m_file.isEmpty() && picture == url(m_file)) cross();
}

void Portrait::cross()
{
    if (!m_waiting) return;
    m_waiting = false;
    m_late.stop();
    m_front = 1 - m_front;
    m_fade.setDuration(Frames::reduced ? 90 : 320);
    m_fade.setStartValue(m_across);
    m_fade.setEndValue(double(m_front));
    m_fade.start();
}

void Portrait::remove()
{
    ++m_run;
    setBusy(false);
    say({});
    clear(m_names);
    show({}, false);
}

void Portrait::setBusy(bool busy)
{
    if (m_busy == busy) return;
    m_busy = busy;
    emit busyChanged();
}

void Portrait::use(const QString& file)
{
    if (m_names.isEmpty() || m_editing) return;
    const int run = ++m_run;
    say({});
    setBusy(true);
    QtConcurrent::run(copied, file, fresh(u"original-"_s, m_names.first())).then(this, [this, run](const QString& whole) {
        if (run != m_run || m_editing) { if (!whole.isEmpty()) QFile::remove(whole); return; }
        setBusy(false);
        if (whole.isEmpty()) return say(u"Couldn\u2019t use that picture"_s);
        m_original = whole;
        m_cut = {};
        m_fresh = m_editing = true;
        m_taken = false;
        emit editingChanged();
    });
}

void Portrait::edit()
{
    if (m_file.isEmpty() || m_editing || m_busy) return;
    QImageReader reader(m_file);
    const QString whole = QFileInfo(reader.text(u"original"_s)).fileName();
    const QStringList part = reader.text(u"cut"_s).split(u' ');
    m_original = m_file;
    m_cut = {};
    if (!whole.isEmpty() && part.size() == 4 && QFileInfo::exists(folder().filePath(whole))) {
        m_original = folder().filePath(whole);
        m_cut = QRectF(part[0].toDouble(), part[1].toDouble(), part[2].toDouble(), part[3].toDouble());
    }
    m_editing = true;
    m_fresh = m_taken = false;
    say({});
    emit editingChanged();
}

void Portrait::take(const QRectF& cut)
{
    if (!m_editing || m_taken || m_names.isEmpty()) return;
    m_taken = true;
    const int run = ++m_run;
    const QString name = m_names.first(), to = fresh(u"picture-"_s, name) + u".png"_s;
    QtConcurrent::run(cutOut, m_original, cut, fresh(u"original-"_s, name), to).then(this, [this, run, to](const QString& whole) {
        if (run != m_run) { QFile::remove(to); return; }
        if (whole.isEmpty()) return say(u"Couldn\u2019t save that picture"_s);
        clear(m_names, {to, whole});
        show(to, false);
    });
}

void Portrait::leave()
{
    if (!m_editing) return;
    if (m_fresh && !m_taken) QFile::remove(m_original);
    m_editing = false;
    m_original.clear();
    emit editingChanged();
}

#ifdef Q_OS_LINUX

namespace {

// What the chooser offers, in the form the portal takes: names, each with kinds of file.
struct Kind { uint how = 1; QString what; }; // 1: by its MIME type
struct Offer { QString name; QList<Kind> kinds; };
QDBusArgument& operator<<(QDBusArgument& a, const Kind& k) { a.beginStructure(); a << k.how << k.what; a.endStructure(); return a; }
const QDBusArgument& operator>>(const QDBusArgument& a, Kind& k) { a.beginStructure(); a >> k.how >> k.what; a.endStructure(); return a; }
QDBusArgument& operator<<(QDBusArgument& a, const Offer& o) { a.beginStructure(); a << o.name << o.kinds; a.endStructure(); return a; }
const QDBusArgument& operator>>(const QDBusArgument& a, Offer& o) { a.beginStructure(); a >> o.name >> o.kinds; a.endStructure(); return a; }

const QString portal = u"org.freedesktop.portal.Desktop"_s, request = u"org.freedesktop.portal.Request"_s;

} // namespace

// The desktop itself is asked. It may show files that the Flatpak can't see, and hands over only
// the chosen one.
void Portrait::choose(QObject* over)
{
    auto bus = QDBusConnection::sessionBus();
    say({});
    // Asked again, the one before closes: it may have got lost behind the window.
    if (!m_request.isEmpty()) {
        bus.disconnect(portal, m_request, request, u"Response"_s, this, SLOT(answered(uint,QVariantMap)));
        bus.send(QDBusMessage::createMethodCall(portal, m_request, request, u"Close"_s));
        m_request.clear();
    }
    qDBusRegisterMetaType<Kind>();
    qDBusRegisterMetaType<QList<Kind>>();
    qDBusRegisterMetaType<Offer>();
    qDBusRegisterMetaType<QList<Offer>>();
    Offer pictures{u"Pictures"_s, {}};
    for (const QByteArray& type : QImageReader::supportedMimeTypes())
        if (std::ranges::any_of(Formats, [&](const char* f) { return type == QByteArray("image/") + f; })) pictures.kinds << Kind{1, QString::fromLatin1(type)};

    // The answer can come before the call returns, so it is listened for where it will be.
    const QString token = u"kumori"_s + QUuid::createUuid().toString(QUuid::Id128);
    m_request = u"/org/freedesktop/portal/desktop/request/%1/%2"_s.arg(bus.baseService().mid(1).replace(u'.', u'_'), token);
    bus.connect(portal, m_request, request, u"Response"_s, this, SLOT(answered(uint,QVariantMap)));
    auto call = QDBusMessage::createMethodCall(portal, u"/org/freedesktop/portal/desktop"_s, u"org.freedesktop.portal.FileChooser"_s, u"OpenFile"_s);
    const auto* window = qobject_cast<QWindow*>(over);
    call << (window && QGuiApplication::platformName() == u"xcb" ? u"x11:"_s + QString::number(window->winId(), 16) : QString())
         << u"Choose Picture"_s
         << QVariantMap{{u"handle_token"_s, token}, {u"filters"_s, QVariant::fromValue(QList<Offer>{pictures})}};
    auto* wait = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this, wait, asked = m_request] {
        wait->deleteLater();
        if (!wait->isError() || asked != m_request) return;
        qWarning("no file chooser: %s", qPrintable(wait->error().message()));
        answered(2, {});
        say(u"Couldn\u2019t open the file chooser"_s);
    });
}

void Portrait::answered(uint code, const QVariantMap& results)
{
    QDBusConnection::sessionBus().disconnect(portal, m_request, request, u"Response"_s, this, SLOT(answered(uint,QVariantMap)));
    m_request.clear();
    const QStringList files = results.value(u"uris"_s).toStringList();
    if (code == 0 && !files.isEmpty()) use(QUrl(files.first()).toLocalFile());
}

#else

void Portrait::answered(uint, const QVariantMap&) {}

void Portrait::choose([[maybe_unused]] QObject* over)
{
    say({});
#ifdef Q_OS_WIN
    if (!m_request.isEmpty()) return; // it is in front of the window already
    m_request = u"open"_s;
    const auto* window = qobject_cast<QWindow*>(over);
    // On a thread of its own, or nothing here would be drawn while it is open.
    QtConcurrent::run([owner = window ? reinterpret_cast<HWND>(window->winId()) : nullptr] {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        std::array<wchar_t, 4096> path{};
        OPENFILENAMEW ask{};
        ask.lStructSize = sizeof ask;
        ask.hwndOwner = owner;
        ask.lpstrFilter = L"Pictures\0*.jpg;*.jpeg;*.png;*.webp;*.gif;*.bmp\0";
        ask.lpstrFile = path.data();
        ask.nMaxFile = DWORD(path.size());
        ask.lpstrTitle = L"Choose Picture";
        ask.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
        const bool chosen = GetOpenFileNameW(&ask);
        if (com) CoUninitialize();
        return chosen ? QString::fromWCharArray(path.data()) : QString();
    }).then(this, [this](const QString& file) {
        m_request.clear();
        if (!file.isEmpty()) use(file);
    });
#endif
}

#endif

} // namespace kumori
