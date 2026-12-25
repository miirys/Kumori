#pragma once

#include <QPointer>
#include <QTimer>

#include <memory>

class QQuickWindow;

namespace kumori {

// Keeps the screen from dimming or locking while a game is on it, since a controller doesn't
// count as someone being there.
class Awake : public QObject {
public:
    Awake();
    ~Awake() override;
    void keep(QQuickWindow* window, bool on);

private:
    struct Native;
    void asked(bool on);
    std::unique_ptr<Native> m_native;
    QPointer<QQuickWindow> m_window;
    bool m_on = false;
};

} // namespace kumori
