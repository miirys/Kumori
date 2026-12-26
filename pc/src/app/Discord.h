#pragma once

#include "core/Settings.h"
#include "gfn/Models.h"

#include <QCoroTask>
#include <QLocalSocket>
#include <QTimer>
#include <QUrl>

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

// Shows the game being played on the player's Discord profile, as Discord shows one that runs on
// this computer. It speaks to the Discord app here as the game's own application, so the name and
// the icon are the ones Discord has for it. Kumori has no application and is never named.
class DiscordPresence : public QObject {
    Q_OBJECT

public:
    explicit DiscordPresence(Settings* settings, QObject* parent = nullptr);
    ~DiscordPresence() override { stop(); }

    void play(const Game& g, const QDateTime& since);
    void stop();

    // Where the list comes from and where Discord may be listening. Tests put their own here.
    QUrl list;
    QStringList places;

private:
    void work(); // the next step towards being shown, whichever that is
    QCoro::Task<void> look(int run);
    void open();
    void close();
    void failed();
    void read();
    void send(quint32 kind, const QByteArray& body);

    Settings* m_settings;
    Game m_game;
    QDateTime m_since;
    QString m_application;
    QLocalSocket m_socket;
    QByteArray m_in;
    QTimer m_again, m_patience;
    int m_run = 0; // goes up with every game; older work lets go
    int m_place = 0;
    bool m_shown = false;
};

} // namespace kumori
