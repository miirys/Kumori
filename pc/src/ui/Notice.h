#pragma once

#include <QObject>
#include <QPointer>
#include <QWindow>

namespace kumori {

// Says something on the desktop while the window is behind others. A click on it brings the window up.
// Where there is no such service the window only asks for attention.
class Notice : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;
    void show(QWindow* window, const QString& title, const QString& text);
    void close(); // it has been seen

private slots:
    void clicked(uint id, const QString& action);
    void allowed(uint id, const QString& token);

private:
    QPointer<QWindow> m_window;
    uint m_id = 0;
    bool m_listening = false;
};

} // namespace kumori
