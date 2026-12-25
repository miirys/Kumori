#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QNetworkAccessManager;

namespace kumori {

// How long each GeForce NOW location takes to answer from here, for the Debug page.
class RegionPing : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed) // name and ms, fastest first; ms -1 failed, -2 waiting
    Q_PROPERTY(bool running READ running NOTIFY changed)

public:
    using QObject::QObject;
    QVariantList rows() const;
    bool running() const { return m_left > 0; }
    // The address that answered fastest, or empty when none has yet.
    QString nearest() const;
    double msOf(const QString& name) const;
    Q_INVOKABLE void run(const QVariantList& regions);

signals:
    void changed();

private:
    struct Row {
        QString name, url;
        double ms = -2;
        int tries = 0;
    };
    void ask(int run, int i);
    QList<Row> m_rows;
    int m_run = 0, m_left = 0;
    QNetworkAccessManager* m_net = nullptr;
};

} // namespace kumori
