#pragma once

#include <QTcpServer>
#include <QTimer>

namespace kumori {

// Waits on this computer, and only there, for the browser to come back from a store's sign-in.
// It hears of nothing but whether that worked, and is closed again after five minutes at most.
class StoreSignIn : public QObject {
    Q_OBJECT

public:
    explicit StoreSignIn(QString store, QObject* parent = nullptr, std::chrono::milliseconds patience = std::chrono::minutes(5));

    // False when all the ports NVIDIA goes back to are taken.
    bool listen(const QList<quint16>& ports = {2259, 6460, 7119, 8870, 9096});
    QString address() const { return QStringLiteral("http://localhost:%1/").arg(m_server.serverPort()); }

signals:
    void done(bool worked);
    void tooLate();

private:
    void answer(QTcpSocket* s);

    const QString m_store;
    QTcpServer m_server;
    QTimer m_patience;
};

} // namespace kumori
