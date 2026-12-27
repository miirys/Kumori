#pragma once

#include <QObject>

#include <atomic>
#include <memory>

class QQuickWindow;

namespace kumori {

// The window's brightness and colours as the system takes them: as on any other window, or in HDR10
// while an HDR picture is on it. That changes with the very frame that has the first such picture,
// and with the first that has none. Only Wayland has it so far.
class HdrWindow : public QObject {
    Q_OBJECT

public:
    explicit HdrWindow(QQuickWindow* window);
    ~HdrWindow() override;
    static HdrWindow* of(const QQuickWindow* window);

    // The system shows windows in HDR, where the display does.
    bool offered() const { return m_offered; }
    // The display the window is on shows HDR now.
    bool lit() const { return m_lit; }

    // The rest is for the render thread. A picture in HDR is part of this frame.
    void expect() { m_wanted = m_ready.load(); }
    bool ready() const { return m_ready; }
    // What is drawn now goes out in HDR10.
    bool on() const { return m_wanted; }

    // For tests, where no system takes part.
    void pretend() { m_ready = true; }

signals:
    void changed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Wayland;
    void set(bool offered, bool lit);

    QQuickWindow* m_window;
    std::unique_ptr<Wayland> m_wl;
    bool m_offered = false, m_lit = false;
    std::atomic<bool> m_ready{false};
    bool m_wanted = false;
};

} // namespace kumori
