#pragma once

#include <QObject>
#include <QRectF>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <array>

namespace kumori {

// The picture the player goes by here, as NVIDIA accounts have none. It is a small copy in the
// app's own folder, one for each account, and never leaves this computer. Beside it lies the whole
// picture it was cut from, so that it can be cut again.
//
// Wherever it is on show, it is drawn from the same two places and the same step between them, so
// that all of them change in the same frame.
class Portrait : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Profile)
    QML_SINGLETON
    Q_PROPERTY(bool chosen READ chosen NOTIFY chosenChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    // A picture just chosen is being read, and one is being cut.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool editing READ editing NOTIFY editingChanged)
    // What it is cut from, and the part in use, in shares of the whole.
    Q_PROPERTY(QUrl original READ original NOTIFY editingChanged)
    Q_PROPERTY(QRectF cut READ cut NOTIFY editingChanged)
    Q_PROPERTY(QUrl first READ first NOTIFY placesChanged)
    Q_PROPERTY(QUrl second READ second NOTIFY placesChanged)
    Q_PROPERTY(double across READ across NOTIFY acrossChanged)

public:
    explicit Portrait(QObject* parent = nullptr);

    bool chosen() const { return !m_file.isEmpty(); }
    QString problem() const { return m_problem; }
    bool busy() const { return m_busy; }
    bool editing() const { return m_editing; }
    QUrl original() const { return url(m_original); }
    QRectF cut() const { return m_cut; }
    QUrl first() const { return url(m_places[0]); }
    QUrl second() const { return url(m_places[1]); }
    double across() const { return m_across; }

    // Opens the system's file chooser over `window`.
    Q_INVOKABLE void choose(QObject* window);
    Q_INVOKABLE void remove();
    Q_INVOKABLE void edit();
    // The new cut is taken, or with nothing taken before it, all stays as it was.
    Q_INVOKABLE void take(const QRectF& cut);
    Q_INVOKABLE void leave();
    // A picture on its way in is ready to be drawn.
    Q_INVOKABLE void decoded(const QUrl& picture);
    void use(const QString& file);

signals:
    void chosenChanged();
    void problemChanged();
    void busyChanged();
    void editingChanged();
    void placesChanged();
    void acrossChanged();

private slots:
    void answered(uint code, const QVariantMap& results);

private:
    static QUrl url(const QString& file) { return file.isEmpty() ? QUrl() : QUrl::fromLocalFile(file); }
    void look();
    void say(const QString& problem);
    void show(const QString& file, bool atOnce);
    void begin();
    void cross();

    void setBusy(bool busy);

    QStringList m_names;  // what the account's files are known by, the best one first
    QString m_file, m_problem, m_request, m_original;
    QRectF m_cut;
    bool m_busy = false, m_editing = false, m_taken = false;
    bool m_fresh = false; // what is being cut was chosen just now
    std::array<QString, 2> m_places;
    int m_front = 0;      // the place on show
    double m_across = 0;
    bool m_waiting = false, m_away = true;
    QVariantAnimation m_fade;
    QTimer m_calm, m_late;
    int m_run = 0;        // the newest choice counts, whichever is read first
};

} // namespace kumori
