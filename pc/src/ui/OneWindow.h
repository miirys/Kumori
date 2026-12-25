#pragma once

#include <QObject>
#include <QPointer>
#include <QVariantMap>

class QWindow;

namespace kumori {

// Starting Kumori again brings up the window that is open instead of a second one, which would
// sign in twice and could take a running game away from the first. The desktop's own way of
// starting programs over D-Bus is what the two talk in.
class OneWindow : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Application")

public:
    using QObject::QObject;
    // True when another Kumori is running and has been asked to show itself.
    bool handOver();
    void setWindow(QWindow* window) { m_window = window; }

public slots:
    Q_SCRIPTABLE void Activate(const QVariantMap& platform);
    Q_SCRIPTABLE void Open(const QStringList& addresses, const QVariantMap& platform);
    Q_SCRIPTABLE void ActivateAction(const QString& name, const QVariantList& values, const QVariantMap& platform);

private:
    QPointer<QWindow> m_window;
};

} // namespace kumori
