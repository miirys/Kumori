#pragma once

#include "core/Http.h"

#include <QDateTime>
#include <QHash>
#include <QString>

#include <optional>

namespace kumori {

struct PlayedSession {
    QString title;
    QString start; // as the service wrote it, so a session seen twice is counted once
    int seconds = 0;
    QDateTime startDate;
    QString store, resolution, device;
    int fps = 0;
    QString id() const { return title + QChar(0x1f) + start; }
    bool operator==(const PlayedSession&) const = default;
};

struct GameTotal {
    QString key, title;
    int seconds = 0;
    int count = 0;
};

// The play history kept on this computer and everything worked out from it.
struct PlayHistory {
    QList<PlayedSession> sessions; // newest first
    QHash<QString, int> seconds;   // by simplified title
    QHash<QString, QDateTime> last;
    QList<GameTotal> games; // most hours first

    static PlayHistory of(QList<PlayedSession> sessions);
    static PlayHistory remembered();
    static PlayHistory remember(const QList<PlayedSession>& more);
    static void forget();
};

namespace playtime {
// "Honkai: Star Rail\u2122" and "honkai star rail" are the same game.
QString key(const QString& title);
QList<PlayedSession> parse(const J& j);
// The account's last year of sessions, on every device, asked for a month at a time.
QCoro::Task<QList<PlayedSession>> fetch(QString token, QString access);
// "142 h", "2 h 40 min", "35 min", "Under a minute", "None".
QString label(double seconds);
}

} // namespace kumori
