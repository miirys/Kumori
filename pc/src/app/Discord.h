#pragma once

#include "core/Settings.h"
#include "gfn/Models.h"

#include <QCoroTask>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <memory>

namespace kumori {

// What tells a game apart from others in Discord's list.
struct DiscordClues {
    QString title;
    QStringList steam, xbox; // its numbers in those stores
    static DiscordClues of(const Game& g);
};

// The game's own application in Discord's public list of games, or nothing when the list has none
// that is surely this game.
QString discordApplication(const QByteArray& list, const DiscordClues& clues);

// The most specific game executable in Discord's list, excluding launchers.
QString discordExecutable(const QJsonArray& executables);

class DiscordPresence : public QObject {
    Q_OBJECT

public:
    explicit DiscordPresence(Settings* settings, QObject* parent = nullptr);
    ~DiscordPresence() override { stop(); }

    void play(const Game& g, const QDateTime& since);
    void stop();

    QUrl list;

private:
    QCoro::Task<void> look(int run);
    void start(const QString& name);

    Settings* m_settings;
    Game m_game;
    QDateTime m_since;
    std::unique_ptr<QTemporaryDir> m_folder;
    QProcess m_helper{this};
    QTimer m_again;
    int m_run = 0;
};

} // namespace kumori
