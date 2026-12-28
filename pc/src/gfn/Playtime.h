#pragma once

#include "core/Http.h"

#include <QDateTime>
#include <QHash>
#include <QString>

#include <optional>

namespace kumori {

struct PlayedSession {
    QString title;
    QString start; // as it was first written, so a session seen twice is counted once
    int seconds = 0;
    QDateTime startDate;
    bool own = false; // written down here, not in the account's list
    QString id() const { return title + QChar(0x1f) + start; }
    bool operator==(const PlayedSession&) const = default;
};

struct GameTotal {
    QString key, title;
    int seconds = 0;
    int count = 0;
};

// What was played with Kumori on this computer and everything worked out from it. The account's own
// list, with every device, is only given to nvidia.com's page, so it is read there (see account/).
struct PlayHistory {
    QList<PlayedSession> sessions; // newest first
    QHash<QString, int> seconds;   // by simplified title
    QHash<QString, QDateTime> last;
    QList<GameTotal> games; // most hours first

    static PlayHistory of(QList<PlayedSession> sessions);
    static PlayHistory remembered();
    static PlayHistory remember(const QList<PlayedSession>& more);
    // The account's own list, with every device. What was written down here gives way to it, but for
    // what is too new to be in it.
    static PlayHistory account(const QList<PlayedSession>& all);
    static void forget();
};

namespace playtime {
// "Honkai: Star Rail\u2122" and "honkai star rail" are the same game.
QString key(const QString& title);
// The list as NVIDIA's playtime page gets it.
QList<PlayedSession> parse(const J& j);
// "142 h", "2 h 40 min", "35 min", "Under a minute", "None".
QString label(double seconds);
}

} // namespace kumori
