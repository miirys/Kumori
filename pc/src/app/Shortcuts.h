#pragma once

#include "input/Keys.h"

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QKeyEvent;

namespace kumori {

class Settings;
class StreamInput;

// The keys that reach Kumori while a game has the keyboard. They start as GeForce NOW's own.
class Shortcuts : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("One per app")
    Q_PROPERTY(QVariantList list READ list NOTIFY changed) // id, name, keys
    Q_PROPERTY(int catching READ catching NOTIFY catchingChanged) // the one waiting for new keys, or -1
    Q_PROPERTY(bool standard READ standard NOTIFY changed)

public:
    Shortcuts(Settings* settings, StreamInput* input, QObject* parent = nullptr);

    QVariantList list() const;
    int catching() const { return m_catching; }
    bool standard() const;
    Q_INVOKABLE QString keys(int id) const;
    Q_INVOKABLE void change(int id);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void reset();
    // The shortcut these keys are, or -1. For presses that reach the interface instead of the game.
    Q_INVOKABLE int which(int scanCode, int key, int modifiers) const;
    // A key pressed while waiting. Returns whether it was taken.
    bool caught(const QKeyEvent& e);

signals:
    void changed();
    void catchingChanged();
    // Those keys already do something else.
    void taken(const QString& name);

private:
    void apply();
    Settings* m_settings;
    StreamInput* m_input;
    std::vector<StreamShortcut> m_table;
    int m_catching = -1;
};

} // namespace kumori
